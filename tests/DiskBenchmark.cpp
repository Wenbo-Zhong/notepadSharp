#include "DiskDocument.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
namespace fs = std::filesystem;
int main() {
    const auto began = std::chrono::steady_clock::now();
    const auto root = fs::temp_directory_path()/("notepadsharp-gib-"+std::to_string(began.time_since_epoch().count()));
    struct Cleanup { fs::path path; ~Cleanup() { std::error_code ec; fs::remove_all(path,ec); } } cleanup{root};
    auto require = [](bool ok,const std::string &why) { if (!ok) throw std::runtime_error(why); };
    try {
        fs::create_directories(root);
        const uint64_t size = 1ull<<30;
        const std::string prefix = "中文😀\r\n";
        const std::string block = prefix+std::string(65536-prefix.size(),'x');
        {
            std::ofstream out(root/"source",std::ios::binary);
            for (uint64_t p = 0;p < size;p += block.size()) out.write(block.data(),block.size());
            require(!!out,"create 1 GiB fixture");
        }
        DiskDocument::Progress progress; std::string error,bytes;
        auto doc = DiskDocument::open((root/"source").u8string(),(root/"cache").u8string(),progress,error);
        require(!!doc,error);
        auto stage = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now()-began).count(); };
        std::cout << "open_seconds=" << stage() << '\n';
        DiskDocument::Location at; DiskDocument::Page page;
        require(doc->linePosition(8193,1,at,progress,error) && at.byte == 8191ull*65536+prefix.size() &&
            doc->lineCount() == 16385 && doc->lineIndexSize() <= 1025,"global sparse line jump in 1 GiB");
        require(doc->textPage(at.byte,page,error) && page.bytes.size() <= 65536,"bounded middle page");
        std::cout << "indexed_seconds=" << stage() << " index_entries=" << doc->lineIndexSize() << '\n';
        const uint64_t marker = size-128;
        require(doc->replace(marker,8,"MARKER42",error),error);
        uint64_t found = 0;
        require(doc->find("MARKER42",0,found,progress,error) && found == marker,"literal full-file search");
        DiskDocument::RegexOptions options; options.timeLimit = 60000; uint64_t matches = 0;
        require(doc->regexReplace(R"(MARKER(\d+))","[$1]",options,matches,progress,error) && matches == 1 && doc->size() == size-4,error);
        std::cout << "regex_seconds=" << stage() << '\n';
        const auto recovery = doc->manifest(); doc.reset();
        doc = DiskDocument::recover(recovery,error,&progress);
        require(!!doc,error);
        require(doc->save((root/"copy").u8string(),progress,error,false),error);
        {
            std::ifstream in(root/"copy",std::ios::binary); std::string actual(65536,0);
            uint64_t offset = 0;
            while (offset < size-4) {
                const auto n = static_cast<size_t>(std::min<uint64_t>(actual.size(),size-4-offset));
                in.read(actual.data(),n); require(static_cast<size_t>(in.gcount()) == n,"saved length");
                for (size_t i = 0;i < n;++i) {
                    const auto p = offset+i;
                    const char expected = p >= marker && p < marker+4 ? "[42]"[p-marker] :
                        block[(p >= marker+4 ? p+4 : p)%block.size()];
                    require(actual[i] == expected,"streamed 1 GiB replacement differs from independent byte model");
                }
                offset += n;
            }
            require(in.peek() == EOF,"no extra saved bytes");
        }
        doc->discard();
        std::cout << "total_seconds=" << stage() << "\n1 GiB open, sparse jump, literal/regex search, rewrite, recovery and streaming validation passed\n";
        return 0;
    } catch (const std::exception &e) { std::cerr << e.what() << '\n'; return 1; }
}
