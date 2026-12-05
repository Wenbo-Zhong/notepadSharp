#pragma once
#include "DiskDocument.h"
#include <algorithm>

struct TextStatistics {
    uint64_t utf8Bytes = 0,characters = 0,words = 0,lines = 1;
    uint64_t charactersWithLineEndings = 0;
    uint64_t selectedCharacters = 0,selectedUtf8Bytes = 0,selectedRanges = 0;
    uint64_t selectedLineBreaks = 0;
    uint64_t summarySelectedCharacters = 0;
    bool summarySelectedKnown = false;
};
// Notepad++ wordCount uses runs outside this exact ASCII delimiter set.
// Vertical tab, form feed, NUL and Unicode spacing characters remain in a run.
inline bool summaryWordDelimiter(unsigned char value) {
    constexpr char delimiters[] = " \t\\.,;:!?()+\r\n-*/=][{}&~\"'`|@$%<>^";
    return std::char_traits<char>::find(delimiters,sizeof(delimiters)-1,static_cast<char>(value)) != nullptr;
}
// One pass with constant memory; CRLF and UTF-8 scalars can cross reader blocks.
inline bool textStatistics(const TextEncoding::ByteReader &read,uint64_t size,
    DiskDocument::Progress &progress,TextStatistics &result,std::string &error) {
    TextStatistics value; value.utf8Bytes = size;
    bool word = false,cr = false;
    progress.bytes = 0;
    for (uint64_t pos = 0;pos < size;) {
        if (progress.cancel) { error = "已取消文档统计。"; return false; }
        const auto count = static_cast<size_t>(std::min<uint64_t>(65536,size-pos)); std::string bytes;
        if (!read(pos,count,bytes,error) || bytes.size() != count) {
            if (error.empty()) error = "统计读取不完整。"; return false;
        }
        for (const unsigned char c : bytes) {
            if ((c&0xc0) != 0x80) ++value.charactersWithLineEndings;
            if ((c&0xc0) != 0x80 && c != '\r' && c != '\n') ++value.characters;
            const bool space = summaryWordDelimiter(c);
            if (!space && !word) ++value.words;
            word = !space;
            if (c == '\r' || (c == '\n' && !cr)) ++value.lines;
            cr = c == '\r';
        }
        pos += count; progress.bytes = pos;
    }
    result = value; return true;
}
