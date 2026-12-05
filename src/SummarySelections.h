#pragma once
#include "TextStatistics.h"
#include <set>

struct SummarySelection {
    uint64_t begin = 0,end = 0,firstLine = 1,lastLine = 1;
};
// Original UTF-8 summary visits the first selected portion of each physical
// line once for every selection whose line span includes it. A sweep preserves
// that behavior without issuing editor calls for every line of a paged file.
inline bool summaryUtf8SelectedCharacters(const TextEncoding::ByteReader &read,uint64_t size,
    const std::vector<SummarySelection> &selections,DiskDocument::Progress &progress,
    uint64_t &result,std::string &error) {
    if (selections.empty()) { result = 0; return true; }
    struct Event { uint64_t line; size_t index; bool start; };
    std::vector<Event> events;
    for (size_t i = 0;i < selections.size();++i) {
        events.push_back({selections[i].firstLine,i,true});
        if (selections[i].lastLine < UINT64_MAX) events.push_back({selections[i].lastLine+1,i,false});
    }
    std::sort(events.begin(),events.end(),[](const auto &a,const auto &b) { return a.line < b.line; });
    std::set<size_t> active;
    uint64_t line = 1,total = 0;
    size_t nextEvent = 0;
    const auto update = [&] {
        while (nextEvent < events.size() && events[nextEvent].line <= line) {
            const auto &event = events[nextEvent++];
            if (event.start) active.insert(event.index); else active.erase(event.index);
        }
    };
    update(); bool cr = false; progress.bytes = 0;
    for (uint64_t position = 0;position < size;) {
        if (progress.cancel) { error = "已取消选区统计。"; return false; }
        const auto count = static_cast<size_t>(std::min<uint64_t>(65536,size-position));
        std::string bytes;
        if (!read(position,count,bytes,error) || bytes.size() != count) {
            if (error.empty()) error = "选区统计读取不完整。";
            return false;
        }
        for (size_t i = 0;i < bytes.size();++i) {
            const auto character = static_cast<unsigned char>(bytes[i]);
            if (cr && character != '\n') { ++line; update(); cr = false; }
            if (character == '\r') cr = true;
            else if (character == '\n') { ++line; update(); cr = false; }
            else if ((character&0xc0) != 0x80 && !active.empty()) {
                const auto &selected = selections[*active.begin()];
                if (position+i >= selected.begin && position+i < selected.end) total += active.size();
            }
        }
        position += count; progress.bytes = position;
        if (nextEvent == events.size() && active.empty()) break;
    }
    result = total;
    return true;
}
