#pragma once
#include "App.h"
#include "DiskDocument.h"
#include <algorithm>

inline void searchSnippet(SearchResult &hit,const std::string &text,size_t lineStart,
                          size_t matchBegin,size_t matchEnd) {
    auto begin = std::max(lineStart,matchBegin > 80 ? matchBegin-80 : 0);
    while (begin < matchBegin && (static_cast<unsigned char>(text[begin])&0xc0) == 0x80) ++begin;
    auto end = std::min(text.find_first_of("\r\n",matchBegin),std::min(text.size(),begin+300));
    while (end > matchBegin && end < text.size() && (static_cast<unsigned char>(text[end])&0xc0) == 0x80) --end;
    hit.snippet = text.substr(begin,end-begin);
    hit.snippetSourceBegin = begin;
    hit.snippetMatchBegin = matchBegin-begin;
    hit.snippetMatchEnd = std::min(matchEnd,end)-begin;
}

inline bool searchSnippet(SearchResult &hit,const DiskDocument &document,uint64_t lineStart,std::string &error) {
    // A page starts at a scalar boundary. A distant hit gets its own bounded
    // fragment, rather than disappearing beyond a line-prefix truncation.
    const auto begin = static_cast<uint64_t>(hit.start);
    const auto end = static_cast<uint64_t>(hit.end);
    DiskDocument::Page page;
    if (!document.textPage(begin-lineStart <= 80 ? lineStart : begin,page,error)) return false;
    auto decodedOffset = [&](uint64_t raw,size_t &offset) {
        const auto count = static_cast<size_t>(std::min(raw,page.end)-page.begin);
        if (TextEncoding::codecName(document.encoding()) == "UTF-8") { offset = count; return true; }
        std::string text; size_t consumed = 0;
        if (!TextEncoding::decodeAvailable(page.bytes.substr(0,count),document.encoding(),text,consumed,error) ||
            consumed != count) return false;
        offset = text.size(); return true;
    };
    size_t a = 0,b = 0;
    if (!decodedOffset(begin,a) || !decodedOffset(end,b)) return false;
    searchSnippet(hit,page.text,0,a,b);
    size_t rawOffset = 0;
    if (TextEncoding::codecName(document.encoding()) == "UTF-8") rawOffset = hit.snippetSourceBegin;
    else if (!TextEncoding::originalPosition(page.bytes,document.encoding(),hit.snippetSourceBegin,rawOffset,error)) return false;
    hit.snippetSourceBegin = page.begin+rawOffset;
    return true;
}
