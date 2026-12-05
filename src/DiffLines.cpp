#include "DiffLines.h"
#include <algorithm>
#include <limits>
#include <stdexcept>
#include <unordered_map>
namespace {
class Diff {
    const std::vector<DiffLine> &a_,&b_;
    size_t aEnd_,bEnd_,work_ = 0;
    const std::function<bool()> &cancel_;
    const ResourceLimits &limits_;
    std::vector<DiffHunk> result_;
    void check(size_t n = 1) {
        work_ += n;
        if (cancel_ && cancel_()) throw std::runtime_error("文本比较已取消。");
        if (work_ > static_cast<size_t>(limits_.diffWork)) throw std::runtime_error("差异比较超过计算资源限额。");
    }
    size_t ap(size_t i) const { return i < a_.size() ? a_[i].start : aEnd_; }
    size_t bp(size_t i) const { return i < b_.size() ? b_[i].start : bEnd_; }
    void hunk(size_t a,size_t ae,size_t b,size_t be) {
        if (result_.size() >= static_cast<size_t>(limits_.diffHunks)) throw std::runtime_error("文本比较超过差异块资源限额。");
        DiffHunk h{ap(a),ap(ae),bp(b),bp(be),a,b};
        if (!result_.empty() && result_.back().leftEnd == h.leftStart && result_.back().rightEnd == h.rightStart) {
            result_.back().leftEnd = h.leftEnd; result_.back().rightEnd = h.rightEnd;
        } else result_.push_back(h);
    }
    void myers(size_t firstA,size_t lastA,size_t firstB,size_t lastB) {
        const int n = static_cast<int>(lastA-firstA),m = static_cast<int>(lastB-firstB);
        if (!n || !m) { hunk(firstA,lastA,firstB,lastB); return; }
        const int maximum = std::min(n+m,limits_.diffDepth),offset = maximum+1,width = 2*maximum+3;
        std::vector<int> frontier(static_cast<size_t>(width),0);
        std::vector<std::vector<int>> trace;
        int found = -1;
        for (int d = 0;d <= maximum;++d) {
            check();
            if ((trace.size()+1)*static_cast<size_t>(width)*sizeof(int) > ResourceLimits::mib(limits_.diffTraceMiB)) break;
            for (int k = -d;k <= d;k += 2) {
                int x = k == -d || (k != d && frontier[offset+k-1] < frontier[offset+k+1]) ? frontier[offset+k+1] : frontier[offset+k-1]+1;
                int y = x-k;
                while (x < n && y < m && a_[firstA+x].key == b_[firstB+y].key) { ++x; ++y; check(); }
                frontier[offset+k] = x;
                if (x >= n && y >= m) { found = d; break; }
                check();
            }
            trace.push_back(frontier); if (found >= 0) break;
        }
        if (found < 0) throw std::runtime_error("无共同锚点且差异过多，超过比较预算；请缩小比较范围。");
        std::vector<char> operations; int x = n,y = m;
        for (int d = found;d > 0;--d) {
            const auto &v = trace[static_cast<size_t>(d-1)]; const int k = x-y;
            const int previousK = k == -d || (k != d && v[offset+k-1] < v[offset+k+1]) ? k+1 : k-1;
            const int previousX = v[offset+previousK],previousY = previousX-previousK;
            while (x > previousX && y > previousY) { operations.push_back('='); --x; --y; }
            if (x == previousX) { operations.push_back('+'); --y; } else { operations.push_back('-'); --x; }
        }
        while (x > 0 && y > 0) { operations.push_back('='); --x; --y; }
        std::reverse(operations.begin(),operations.end());
        size_t ai = firstA,bi = firstB,startA = ai,startB = bi; bool changing = false;
        for (const auto op : operations) {
            if (op == '=') {
                if (changing) { hunk(startA,ai,startB,bi); changing = false; }
                ++ai; ++bi;
            } else {
                if (!changing) { startA = ai; startB = bi; changing = true; }
                if (op == '-') ++ai; else ++bi;
            }
        }
        if (changing) hunk(startA,ai,startB,bi);
    }
    void range(size_t a,size_t ae,size_t b,size_t be,unsigned depth) {
        check();
        while (a < ae && b < be && a_[a].key == b_[b].key) { ++a; ++b; check(); }
        while (a < ae && b < be && a_[ae-1].key == b_[be-1].key) { --ae; --be; check(); }
        if (a == ae && b == be) return;
        if (a == ae || b == be) { hunk(a,ae,b,be); return; }
        if (depth > 64) throw std::runtime_error("差异锚点递归超过预算。");
        // Unique common lines split distant edits into small exact Myers problems.
        // Cap the anchor table independently of file byte size.
        struct Entry { size_t a = 0,b = 0; unsigned countA = 0,countB = 0; };
        std::vector<std::pair<size_t,size_t>> anchors;
        if ((ae-a)+(be-b) > 64) {
            std::unordered_map<std::string_view,Entry> unique;
            unique.reserve(std::min<size_t>(ae-a,200000));
            const size_t stride = (ae-a+199999)/200000;
            for (size_t i = a;i < ae;i += stride) { unique.try_emplace(a_[i].key); check(); }
            // Count across the entire range so a sampled duplicate never becomes a false unique anchor.
            for (size_t i = a;i < ae;++i) {
                const auto found = unique.find(a_[i].key);
                if (found != unique.end()) { found->second.a = i; ++found->second.countA; }
                check();
            }
            for (size_t i = b;i < be;++i) { const auto found = unique.find(b_[i].key); if (found != unique.end()) { found->second.b = i; ++found->second.countB; } check(); }
            for (size_t i = a;i < ae;++i) {
                const auto found = unique.find(a_[i].key); if (found == unique.end()) continue;
                const auto &e = found->second;
                if (e.countA == 1 && e.countB == 1) anchors.emplace_back(i,e.b);
            }
        }
        if (anchors.empty()) { myers(a,ae,b,be); return; }
        std::vector<size_t> tails,previous(anchors.size(),std::numeric_limits<size_t>::max());
        for (size_t i = 0;i < anchors.size();++i) {
            auto it = std::lower_bound(tails.begin(),tails.end(),anchors[i].second,[&](size_t n,size_t value) { return anchors[n].second < value; });
            const auto position = static_cast<size_t>(it-tails.begin());
            if (position) previous[i] = tails[position-1];
            if (it == tails.end()) tails.push_back(i); else *it = i;
        }
        std::vector<size_t> chain;
        for (size_t i = tails.back();i != std::numeric_limits<size_t>::max();i = previous[i]) chain.push_back(i);
        std::reverse(chain.begin(),chain.end());
        for (const auto i : chain) { range(a,anchors[i].first,b,anchors[i].second,depth+1); a = anchors[i].first+1; b = anchors[i].second+1; }
        range(a,ae,b,be,depth+1);
    }
public:
    Diff(const std::vector<DiffLine> &a,const std::vector<DiffLine> &b,size_t ae,size_t be,const std::function<bool()> &cancel,
         const ResourceLimits &limits)
        : a_(a),b_(b),aEnd_(ae),bEnd_(be),cancel_(cancel),limits_(limits) {}
    std::vector<DiffHunk> run() { range(0,a_.size(),0,b_.size(),0); return std::move(result_); }
};
}
bool compareLines(const std::vector<DiffLine> &left,const std::vector<DiffLine> &right,size_t leftEnd,size_t rightEnd,
                  std::vector<DiffHunk> &hunks,std::string &error,const std::function<bool()> &cancel,const ResourceLimits &limits) {
    error.clear(); hunks.clear();
    if (!validateResourceLimits(limits) || left.size() > static_cast<size_t>(limits.diffLines) ||
        right.size() > static_cast<size_t>(limits.diffLines)) { error = "文本比较超过行数资源限额。"; return false; }
    try { Diff diff(left,right,leftEnd,rightEnd,cancel,limits); hunks = diff.run(); return true; }
    catch (const std::exception &e) { error = e.what(); return false; }
}
