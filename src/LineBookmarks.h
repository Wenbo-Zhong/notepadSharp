#pragma once
#include <algorithm>
#include <cstdint>
#include <cstddef>
#include <vector>

// One-based inclusive intervals. Inverting a billion consecutive lines stays O(intervals).
class LineBookmarks {
public:
    struct Range { uint64_t first, last; };
    explicit LineBookmarks(size_t maximum = 100000) : maximum_(maximum) {}
    void setRangeLimit(size_t maximum) { maximum_ = maximum; }
    size_t rangeLimit() const { return maximum_; }
    const std::vector<Range> &ranges() const { return ranges_; }
    bool empty() const { return ranges_.empty(); }
    void clear() { ranges_.clear(); }
    void clamp(uint64_t count) {
        auto it = std::find_if(ranges_.begin(),ranges_.end(),[&](const Range &r) { return r.last >= count; });
        if (it == ranges_.end()) return;
        if (it->first <= count && count) { it->last = count; ++it; }
        ranges_.erase(it,ranges_.end());
    }
    bool contains(uint64_t line) const {
        const auto it = std::lower_bound(ranges_.begin(),ranges_.end(),line,
            [](const Range &r,uint64_t value) { return r.last < value; });
        return it != ranges_.end() && it->first <= line;
    }
    bool add(uint64_t first,uint64_t last) {
        if (!first || first > last) return false;
        auto a = std::lower_bound(ranges_.begin(),ranges_.end(),first,
            [](const Range &r,uint64_t value) { return r.last < value-1; });
        auto b = a;
        while (b != ranges_.end() && (b->first <= last || b->first-last == 1)) {
            first = std::min(first,b->first); last = std::max(last,b->last); ++b;
        }
        if (a == b && ranges_.size() >= maximum_) return false;
        const auto index = a-ranges_.begin();
        ranges_.erase(a,b); ranges_.insert(ranges_.begin()+index,{first,last}); return true;
    }
    bool toggle(uint64_t line) {
        if (!contains(line)) return add(line,line);
        LineBookmarks next(maximum_);
        for (const auto &r : ranges_) {
            if (line < r.first || line > r.last) { if (!next.add(r.first,r.last)) return false; }
            else {
                if (r.first < line && !next.add(r.first,line-1)) return false;
                if (line < r.last && !next.add(line+1,r.last)) return false;
            }
        }
        *this = std::move(next); return true;
    }
    bool remove(uint64_t first,uint64_t last) {
        LineBookmarks next(maximum_);
        for (const auto &r : ranges_) {
            if (r.last < first || r.first > last) { if (!next.add(r.first,r.last)) return false; }
            else {
                if (r.first < first && !next.add(r.first,first-1)) return false;
                if (r.last > last && !next.add(last+1,r.last)) return false;
            }
        }
        *this = std::move(next); return true;
    }
    bool invert(uint64_t count) {
        LineBookmarks next(maximum_); uint64_t begin = 1;
        for (const auto &r : ranges_) {
            if (begin <= count && begin < r.first && !next.add(begin,std::min(count,r.first-1))) return false;
            if (r.last >= count) { *this = std::move(next); return true; }
            begin = r.last+1;
        }
        if (begin <= count && !next.add(begin,count)) return false;
        *this = std::move(next); return true;
    }
    uint64_t next(uint64_t line,bool backwards) const {
        if (empty()) return 0;
        if (backwards) {
            for (auto it = ranges_.rbegin();it != ranges_.rend();++it)
                if (it->first < line) return std::min(line-1,it->last);
            return ranges_.back().last;
        }
        for (const auto &r : ranges_) if (r.last > line) return std::max(line+1,r.first);
        return ranges_.front().first;
    }
    // Scintilla merges markers on deleted lines into the first surviving line.
    bool splice(uint64_t first,uint64_t removed,uint64_t added) {
        LineBookmarks next(maximum_);
        for (const auto &r : ranges_) {
            if (r.first <= first && !next.add(r.first,std::min(first,r.last))) return false;
            if (removed && r.last > first && r.first <= first+removed && !next.add(first,first)) return false;
            if (r.last > first+removed &&
                !next.add(std::max(r.first,first+removed+1)-removed+added,r.last-removed+added)) return false;
        }
        *this = std::move(next); return true;
    }
private:
    size_t maximum_;
    std::vector<Range> ranges_;
};
