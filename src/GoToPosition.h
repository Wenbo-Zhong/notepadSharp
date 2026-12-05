#pragma once
#include "TextEncoding.h"
#include <algorithm>
#include <cstdint>

struct GoToRequest {
    uint64_t position = 0,column = 1;
    bool offset = false,cancelled = true;
};

// The original POSITIONBEFORE/POSITIONAFTER pair advances an interior UTF-8
// or CRLF offset to the complete following boundary.
inline bool normalizeGoToOffset(const TextEncoding::ByteReader &read,uint64_t size,uint64_t input,
    uint64_t &result,std::string &error) {
    auto position = std::min(input,size);
    if (position < size) {
        std::string bytes;
        const auto count = static_cast<size_t>(std::min<uint64_t>(4,size-position));
        if (!read(position,count,bytes,error) || bytes.size() != count) {
            if (error.empty()) error = "无法读取跳转位置。";
            return false;
        }
        size_t continuation = 0;
        while (continuation < bytes.size() && (static_cast<unsigned char>(bytes[continuation])&0xc0) == 0x80)
            ++continuation;
        position += continuation;
    }
    if (position > 0 && position < size) {
        std::string pair;
        if (!read(position-1,2,pair,error) || pair.size() != 2) {
            if (error.empty()) error = "无法读取跳转位置的换行边界。";
            return false;
        }
        if (pair == "\r\n") ++position;
    }
    result = position;
    return true;
}
