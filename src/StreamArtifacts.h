#pragma once
#include "DiskDocument.h"
#include <memory>

namespace StreamArtifacts {
enum class Hash { Md5, Sha1, Sha256, Sha3, Crc32, Sha512 };
const char *hashName(Hash algorithm);
// Hash raw bytes, including BOM/NUL and all composed edit pieces. Failure leaves result intact.
bool hash(const TextEncoding::ByteReader &read,uint64_t size,Hash algorithm,
          DiskDocument::Progress &progress,std::string &result,std::string &error);
// Pins an open regular file and rejects observable replacement/modification during reading.
bool hashFile(const std::string &path,Hash algorithm,DiskDocument::Progress &progress,
              std::string &result,std::string &error);

// Private, immutable UTF-8 snapshot. Local edits layer a small spool over pinned
// prefix/suffix segments; read/window expose the complete logical text.
class PrintSnapshot {
    std::string directory_,path_;
    uint64_t size_ = 0;
    struct Checkpoint { uint64_t source = 0,utf8 = 0; };
    std::vector<Checkpoint> positions_;
    std::unique_ptr<DiskDocument> original_;
    std::shared_ptr<const PrintSnapshot> previous_;
    unsigned layerDepth_ = 0;
    uint64_t begin_ = 0,oldEnd_ = 0,newEnd_ = 0,rawBegin_ = 0,rawOldEnd_ = 0,rawNewEnd_ = 0;
    bool mapPosition(uint64_t input,bool fromSource,uint64_t &output,
        DiskDocument::Progress &progress,std::string &error) const;
    PrintSnapshot() = default;
public:
    static std::shared_ptr<PrintSnapshot> create(const DiskDocument &document,bool hex,
        DiskDocument::Progress &progress,std::string &error,const std::shared_ptr<const PrintSnapshot> &previous = {});
    ~PrintSnapshot();
    PrintSnapshot(const PrintSnapshot &) = delete;
    PrintSnapshot &operator=(const PrintSnapshot &) = delete;
    uint64_t size() const { return size_; }
    const std::string &path() const { return path_; }
    bool read(uint64_t begin,size_t count,std::string &bytes,std::string &error) const;
    bool changeFrom(const PrintSnapshot &before,uint64_t &begin,uint64_t &oldEnd,uint64_t &newEnd) const {
        if (previous_.get() != &before) return false;
        begin = begin_; oldEnd = oldEnd_; newEnd = newEnd_; return true;
    }
    uint64_t storedBytes() const { return previous_ ? newEnd_-begin_ : size_; }
    // Complete UTF-8 scalars and CRLF only; never loads more than count bytes.
    bool window(uint64_t begin,size_t count,std::string &text,std::string &error) const;
    // Exact source/UTF-8 mapping retains the original encoded snapshot, including legacy
    // encodings with multiple byte representations of the same Unicode character.
    bool sourcePosition(uint64_t utf8,uint64_t &source,DiskDocument::Progress &progress,std::string &error) const {
        return mapPosition(utf8,false,source,progress,error);
    }
    bool utf8Position(uint64_t source,uint64_t &utf8,DiskDocument::Progress &progress,std::string &error) const {
        return mapPosition(source,true,utf8,progress,error);
    }
};
}
