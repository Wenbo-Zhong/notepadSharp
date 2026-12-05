#pragma once
#include "DiskDocument.h"
#include <array>

// A fixed-size raster of the complete source, never a second editor document.
// Rows use global logical lines (raw bytes for binary or a single huge line).
struct DiskOverview {
    static constexpr size_t Rows = 1024, Columns = 96;
    std::array<unsigned char,Rows*Columns> pixels{};
    uint64_t total = 1;
    bool byteAxis = false;
    std::string version;
    static size_t scaled(uint64_t value,uint64_t total,size_t extent) {
        return std::min(extent-1,static_cast<size_t>(static_cast<long double>(value)*extent/std::max<uint64_t>(1,total)));
    }
    bool build(const DiskDocument &doc,DiskDocument::Progress &progress,std::string &error,
        const std::vector<std::pair<uint64_t,uint64_t>> &hidden = {}) {
        pixels.fill(0);
        if (!doc.binary() && !doc.buildLineIndex(progress,error)) return false;
        byteAxis = doc.binary() || doc.lineCount() <= 1;
        total = std::max<uint64_t>(1,byteAxis ? doc.size() : doc.lineCount());
        if (!byteAxis) for (const auto &range : hidden) total -= std::min(total-1,range.second-range.first);
        uint64_t line = 0,column = 0; bool cr = false;
        uint64_t removed = 0; size_t hiddenIndex = 0;
        auto mark = [&](uint32_t cp,uint64_t begin,uint64_t) {
            if (progress.cancel) return false;
            if (cr && cp != '\n') { ++line; column = 0; }
            cr = false;
            while (hiddenIndex < hidden.size() && line >= hidden[hiddenIndex].second) {
                removed += hidden[hiddenIndex].second-hidden[hiddenIndex].first; ++hiddenIndex;
            }
            const bool skip = !byteAxis && hiddenIndex < hidden.size() && line >= hidden[hiddenIndex].first;
            const auto row = scaled(byteAxis ? begin : line-removed,total,Rows);
            const auto col = byteAxis ? static_cast<size_t>(begin%Columns) : std::min<uint64_t>(Columns-1,column);
            if (cp > 32 && !skip) pixels[row*Columns+col] = cp >= '0' && cp <= '9' ? 2 :
                ((cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z') || cp >= 128) ? 1 : 3;
            if (cp == '\r') cr = true;
            else if (cp == '\n') { ++line; column = 0; }
            else column += cp == '\t' ? 4 : 1;
            return true;
        };
        bool ok;
        if (doc.binary()) {
            uint64_t offset = 0;
            ok = doc.exportBytes([&](const char *data,size_t count) {
                for (size_t n = 0;n < count;++n) if (!mark(static_cast<unsigned char>(data[n]),offset++,0)) return false;
                return true;
            },progress,error);
        } else ok = TextEncoding::scan([&](uint64_t p,size_t n,std::string &b,std::string &e) { return doc.read(p,n,b,e); },
            doc.size(),doc.contentStart(),doc.encoding(),mark,[&] { return progress.cancel.load(); },error);
        if (progress.cancel) { error = "文档地图生成已取消。"; return false; }
        if (ok) version = doc.version();
        return ok;
    }
};
