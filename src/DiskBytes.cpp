#include "DiskBytes.h"
#include <array>
#include <limits>
#include <stdexcept>

namespace {
bool valid(const DiskBytePattern &p) {
    return !p.bytes.empty() && p.bytes.size() <= DiskBytePattern::Limit && p.bytes.size() == p.masks.size();
}
bool scan(const DiskDocument &document,DiskBytePattern pattern,uint64_t begin,uint64_t end,
    bool backwards,bool overlap,const std::function<bool(DiskDocument::Match)> &visit,
    DiskDocument::Progress &progress,std::string &error) {
    if (progress.cancel) { error = "字节搜索已取消。"; return false; }
    const auto length = pattern.bytes.size();
    if (length > end-begin) return true;
    if (backwards) {
        std::reverse(pattern.bytes.begin(),pattern.bytes.end());
        std::reverse(pattern.masks.begin(),pattern.masks.end());
    }
    auto matches = [&](size_t i,unsigned char c) {
        const auto mask = static_cast<unsigned char>(pattern.masks[i]);
        return (c&mask) == (static_cast<unsigned char>(pattern.bytes[i])&mask);
    };
    // A masked Horspool table remains safe when wildcard tokens match many bytes.
    std::array<size_t,256> shifts; shifts.fill(length);
    for (size_t i = 0;i+1 < length;++i)
        for (unsigned c = 0;c < 256;++c) if (matches(i,c)) shifts[c] = length-1-i;
    std::string carry;
    uint64_t read = 0,next = 0,ticks = 0;
    while (read < end-begin) {
        if (progress.cancel) { error = "字节搜索已取消。"; return false; }
        const auto n = static_cast<size_t>(std::min<uint64_t>(DiskDocument::PageBytes,end-begin-read));
        std::string chunk;
        if (!document.read(backwards ? end-read-n : begin+read,n,chunk,error)) return false;
        if (backwards) std::reverse(chunk.begin(),chunk.end());
        const auto base = read-carry.size();
        carry += chunk; read += chunk.size(); progress.bytes += chunk.size();
        for (uint64_t i = next-base;i+length <= carry.size();) {
            if (!(++ticks%1024) && progress.cancel) { error = "字节搜索已取消。"; return false; }
            size_t j = length;
            while (j && matches(j-1,static_cast<unsigned char>(carry[i+j-1]))) --j;
            if (!j) {
                const auto at = backwards ? end-(base+i+length) : begin+base+i;
                if (!visit({at,at+length})) return !progress.cancel && error.empty();
                i += overlap ? 1 : length;
            } else i += shifts[static_cast<unsigned char>(carry[i+length-1])];
            next = base+i;
        }
        const auto keep = std::min(carry.size(),length-1);
        carry.erase(0,carry.size()-keep);
        next = std::max(next,read-keep);
    }
    if (progress.cancel) { error = "字节搜索已取消。"; return false; }
    return true;
}
}

bool parseDiskBytePattern(const std::string &input,bool hex,const std::string &encoding,
    bool wildcards,DiskBytePattern &output,std::string &error) {
    error.clear(); DiskBytePattern parsed;
    if (!hex) {
        if (!encodeDiskFragment(input,encoding,parsed.bytes,error)) return false;
        parsed.masks.assign(parsed.bytes.size(),static_cast<char>(0xff));
    } else {
        int high = -1,highMask = 0;
        for (unsigned char c : input) {
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                if (high >= 0) { error = "每个字节需两个相邻的数字或 ?。"; return false; }
                continue;
            }
            const int value = c >= '0' && c <= '9' ? c-'0' :
                c >= 'a' && c <= 'f' ? c-'a'+10 : c >= 'A' && c <= 'F' ? c-'A'+10 :
                c == '?' && wildcards ? 0 : -1;
            if (value < 0) { error = wildcards ? "只接受十六进制数字、? 和空白。" : "替换字节不能包含通配符。"; return false; }
            const int mask = c == '?' ? 0 : 15;
            if (high < 0) { high = value; highMask = mask; }
            else {
                parsed.bytes += static_cast<char>((high<<4)|value);
                parsed.masks += static_cast<char>((highMask<<4)|mask); high = -1;
            }
            if (parsed.bytes.size() > DiskBytePattern::Limit) { error = "字节模式超过 4096 字节。"; return false; }
        }
        if (high >= 0) { error = "十六进制模式需完整字节对。"; return false; }
    }
    if (parsed.bytes.size() > DiskBytePattern::Limit) { error = "字节模式超过 4096 字节。"; return false; }
    output = std::move(parsed); return true;
}

bool searchDiskBytes(const DiskDocument &document,const DiskBytePattern &pattern,
    const DiskByteOptions &options,uint64_t start,bool enumerate,DiskDocument::SearchResult &result,
    DiskDocument::Progress &progress,std::string &error) {
    error.clear();
    const auto begin = options.begin,end = std::min(options.end,document.size());
    if (!valid(pattern) || begin > end || options.resultLimit > 1000000) { error = "字节搜索参数无效。"; return false; }
    DiskDocument::SearchResult found;
    auto visit = [&](DiskDocument::Match match) {
        if (!found.found) { found.match = match; found.found = true; }
        ++found.count;
        if (enumerate && options.resultLimit) {
            if (found.matches.size() < options.resultLimit) found.matches.push_back(match);
            else found.limited = true;
        }
        return enumerate;
    };
    const auto at = std::clamp(start,begin,end);
    if (enumerate) {
        if (!scan(document,pattern,begin,end,false,false,visit,progress,error)) return false;
    } else {
        if (!scan(document,pattern,options.backwards ? begin : at,options.backwards ? at : end,
                options.backwards,true,visit,progress,error)) return false;
        if (!found.found && options.wrap) {
            // The caret splits candidate positions, not match contents. A wrapped
            // match may cross that caret while remaining inside the selected scope.
            if (!scan(document,pattern,begin,end,options.backwards,true,[&](DiskDocument::Match match) {
                    if (options.backwards ? match.end <= at : match.begin >= at) return false;
                    return visit(match);
                },progress,error)) return false;
            found.wrapped = found.found;
        }
    }
    if (progress.cancel) { error = "字节搜索已取消。"; return false; }
    result = std::move(found); return true;
}

bool replaceDiskBytes(DiskDocument &document,const DiskBytePattern &pattern,const std::string &replacement,
    const DiskByteOptions &options,const DiskDocument::Match *only,uint64_t &count,
    DiskDocument::Progress &progress,std::string &error) {
    error.clear();
    const auto begin = options.begin,end = std::min(options.end,document.size());
    if (!valid(pattern) || begin > end || replacement.size() > DiskBytePattern::Limit || !options.replaceLimit) {
        error = "字节替换参数无效。"; return false;
    }
    if (progress.cancel) { error = "字节替换已取消。"; return false; }
    DiskByteOptions probe = options; probe.wrap = probe.backwards = false; probe.resultLimit = 0;
    if (only) {
        if (only->begin < begin || only->end > end || only->end < only->begin || only->end-only->begin != pattern.bytes.size()) {
            error = "替换匹配范围无效。"; return false;
        }
        probe.begin = only->begin; probe.end = only->end;
    }
    DiskDocument::SearchResult first;
    if (!searchDiskBytes(document,pattern,probe,probe.begin,false,first,progress,error)) return false;
    if (!first.found) { if (only) { error = "此处字节已不匹配。"; return false; } count = 0; return true; }
    uint64_t matches = 0,out = 0,last = 0;
    const auto maximum = options.growthLimit > uint64_t(INT64_MAX)-document.size() ?
        uint64_t(INT64_MAX) : document.size()+options.growthLimit;
    const bool published = document.rewrite([&](const FileByteSink &sink,std::string &failure) {
        auto emit = [&](const char *bytes,size_t n) {
            if (progress.cancel) { failure = "字节替换已取消。"; return false; }
            if (n > maximum-out) { failure = "字节替换超过输出增长预算。"; return false; }
            if (!sink(bytes,n)) return false;
            out += n; return true;
        };
        auto copy = [&](uint64_t from,uint64_t to) {
            while (from < to) {
                std::string bytes;
                if (!document.read(from,static_cast<size_t>(std::min<uint64_t>(DiskDocument::PageBytes,to-from)),bytes,failure) ||
                    !emit(bytes.data(),bytes.size())) return false;
                from += bytes.size();
            }
            return true;
        };
        if (!scan(document,pattern,probe.begin,std::min(probe.end,document.size()),false,false,[&](DiskDocument::Match match) {
                if (matches == options.replaceLimit) { failure = "字节替换超过匹配数量预算。"; return false; }
                if (!copy(last,match.begin) || !emit(replacement.data(),replacement.size())) return false;
                last = match.end; ++matches; return true;
            },progress,failure)) return false;
        return copy(last,document.size());
    },progress,error);
    if (published) count = matches;
    return published;
}
