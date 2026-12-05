#pragma once
#include "DiskDocument.h"

struct DiskBytePattern {
    static constexpr size_t Limit = 4096;
    std::string bytes, masks;
};
// Hex accepts adjacent pairs or whitespace separators; ? matches one nibble.
// Text is encoded without a BOM, so the pattern matches bytes inside the file.
bool parseDiskBytePattern(const std::string &input,bool hex,const std::string &encoding,
    bool wildcards,DiskBytePattern &output,std::string &error);
struct DiskByteOptions {
    uint64_t begin = 0,end = UINT64_MAX;
    bool backwards = false,wrap = true;
    size_t resultLimit = 100000;
    uint64_t replaceLimit = 1000000,growthLimit = 1024ULL*1024*1024;
};
bool searchDiskBytes(const DiskDocument &document,const DiskBytePattern &pattern,
    const DiskByteOptions &options,uint64_t start,bool enumerate,DiskDocument::SearchResult &result,
    DiskDocument::Progress &progress,std::string &error);
// Matches and offsets are raw bytes, including NUL/BOM. Replace-all consumes
// non-overlapping matches. Failures and cancellation never publish partial output.
bool replaceDiskBytes(DiskDocument &document,const DiskBytePattern &pattern,const std::string &replacement,
    const DiskByteOptions &options,const DiskDocument::Match *only,uint64_t &count,
    DiskDocument::Progress &progress,std::string &error);
