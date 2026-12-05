#include "DiskDocument.h"
#include "IcuData.h"
#include "SearchOptions.h"
#include "SearchWord.h"
#include "UnicodeRegex.h"
#include "DiskRegexIterator.h"
#include <boost/regex.hpp>
#ifdef _WIN32
#include <boost/regex/v5/w32_regex_traits.hpp>
#else
#include "RegexTraits.h"
#endif
#include <unicode/utext.h>
#include <unicode/uregex.h>
#include <unicode/utf16.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <stdexcept>
namespace fs = std::filesystem;
namespace {
void check(UErrorCode status) { if (U_FAILURE(status)) throw std::runtime_error(u_errorName(status)); }
struct FileText {
    std::string path;
    int64_t length;
    std::ifstream file;
    std::array<UChar,32770> chunk{};
    std::shared_ptr<std::atomic<bool>> failed;
    FileText(const std::string &p,int64_t n,std::shared_ptr<std::atomic<bool>> f)
        : path(p),length(n),file(fs::u8path(p),std::ios::binary),failed(std::move(f)) {}
};
FileText &data(UText *text) { return *static_cast<FileText *>(const_cast<void *>(text->context)); }
UBool U_CALLCONV access(UText *text,int64_t requested,UBool forward) {
    auto &d = data(text);
    const int64_t index = std::max<int64_t>(0,std::min(requested,d.length));
    const int64_t wanted = !forward && index ? index-1 : index;
    int64_t begin = (wanted/32768)*32768;
    int64_t end = std::min(d.length,begin+32769);
    if (begin) --begin;
    const int32_t count = static_cast<int32_t>(end-begin);
    std::array<char,65540> bytes{};
    d.file.clear(); d.file.seekg(begin*2);
    d.file.read(bytes.data(),static_cast<std::streamsize>(count)*2);
    if (d.file.gcount() != static_cast<std::streamsize>(count)*2) {
        *d.failed = true; text->chunkLength = text->chunkOffset = 0;
        text->chunkNativeStart = text->chunkNativeLimit = index; return false;
    }
    for (int32_t i = 0;i < count;++i) d.chunk[i] = static_cast<unsigned char>(bytes[i*2])|(static_cast<unsigned char>(bytes[i*2+1])<<8);
    int32_t first = 0,last = count;
    if (first < last && d.chunk[first] >= 0xdc00 && d.chunk[first] <= 0xdfff) { ++first; ++begin; }
    if (first < last && d.chunk[last-1] >= 0xd800 && d.chunk[last-1] <= 0xdbff) { --last; --end; }
    text->chunkContents = d.chunk.data()+first;
    text->chunkNativeStart = begin; text->chunkNativeLimit = end;
    text->chunkLength = text->nativeIndexingLimit = last-first;
    text->chunkOffset = static_cast<int32_t>(std::max<int64_t>(0,std::min<int64_t>(index-begin,text->chunkLength)));
    return forward ? index < end : index > begin;
}
int64_t U_CALLCONV length(UText *text) { return data(text).length; }
int32_t U_CALLCONV extract(UText *text,int64_t begin,int64_t end,UChar *output,int32_t capacity,UErrorCode *status) {
    if (U_FAILURE(*status)) return 0;
    if (begin < 0 || end < begin || end > data(text).length || end-begin > INT32_MAX || capacity < 0 || (!output && capacity)) {
        *status = U_INDEX_OUTOFBOUNDS_ERROR; return 0;
    }
    const int32_t size = static_cast<int32_t>(end-begin);
    int32_t written = 0;
    while (written < std::min(size,capacity)) {
        if (!access(text,begin+written,true)) { *status = U_FILE_ACCESS_ERROR; return 0; }
        const int32_t n = std::min({size-written,capacity-written,text->chunkLength-text->chunkOffset});
        std::copy_n(text->chunkContents+text->chunkOffset,n,output+written); written += n;
    }
    if (capacity > size) output[size] = 0;
    else if (size > capacity) *status = U_BUFFER_OVERFLOW_ERROR;
    else *status = U_STRING_NOT_TERMINATED_WARNING;
    access(text,end,false);
    return size;
}
void U_CALLCONV close(UText *text) { delete static_cast<const FileText *>(text->context); text->context = nullptr; }
UText *openDiskText(UText *text,const std::string &path,int64_t size,std::shared_ptr<std::atomic<bool>> failed,UErrorCode *status);
UText *U_CALLCONV clone(UText *dest,const UText *source,UBool deep,UErrorCode *status) {
    if (U_FAILURE(*status)) return nullptr;
    if (deep) { *status = U_UNSUPPORTED_ERROR; return nullptr; }
    const auto &d = *static_cast<const FileText *>(source->context);
    auto *result = openDiskText(dest,d.path,d.length,d.failed,status);
    if (result) access(result,source->chunkNativeStart+source->chunkOffset,true);
    return result;
}
const UTextFuncs table = {sizeof(UTextFuncs),0,0,0,clone,length,access,extract,nullptr,nullptr,nullptr,nullptr,close,nullptr,nullptr,nullptr};
UText *openDiskText(UText *text,const std::string &path,int64_t size,std::shared_ptr<std::atomic<bool>> failed,UErrorCode *status) {
    text = utext_setup(text,0,status);
    if (U_FAILURE(*status)) return nullptr;
    try {
        auto context = std::make_unique<FileText>(path,size,std::move(failed));
        if (!context->file) { *status = U_FILE_ACCESS_ERROR; return nullptr; }
        text->pFuncs = &table; text->context = context.release();
        access(text,0,true); return text;
    } catch (...) { *status = U_MEMORY_ALLOCATION_ERROR; return nullptr; }
}
UBool U_CALLCONV matchProgress(const void *context,int32_t) {
    return !static_cast<const DiskDocument::Progress *>(context)->cancel.load();
}
UBool U_CALLCONV findProgress(const void *context,int64_t) {
    return !static_cast<const DiskDocument::Progress *>(context)->cancel.load();
}
std::u16string wide(const std::string &text) {
    std::string bytes,error;
    if (!TextEncoding::encode(text,"UTF-16 LE (no BOM)",bytes,error)) throw std::runtime_error(error);
    std::u16string out(bytes.size()/2,0);
    for (size_t i = 0;i < out.size();++i) out[i] = static_cast<unsigned char>(bytes[i*2])|(static_cast<unsigned char>(bytes[i*2+1])<<8);
    return out;
}
struct Token { std::u16string text; int group = -1; };
std::vector<Token> replacementTokens(const std::string &text,URegularExpression *regex) {
    const auto source = wide(text); std::vector<Token> tokens; std::u16string literal;
    UErrorCode status = U_ZERO_ERROR;
    const auto count = uregex_groupCount(regex,&status); check(status);
    auto flush = [&] { if (!literal.empty()) { tokens.push_back({literal,-1}); literal.clear(); } };
    for (size_t i = 0;i < source.size();++i) {
        const auto c = source[i];
        if (c == '\\') {
            if (++i == source.size()) throw std::runtime_error("Replacement ends with a backslash");
            const auto e = source[i];
            literal += e == 'n' ? '\n' : e == 'r' ? '\r' : e == 't' ? '\t' : e;
        } else if (c == '$') {
            flush(); int group = 0;
            if (i+1 < source.size() && source[i+1] == '{') {
                const auto end = source.find('}',i+2);
                if (end == std::u16string::npos) throw std::runtime_error("Unclosed named capture");
                const auto name = source.substr(i+2,end-i-2);
                group = uregex_groupNumberFromName(regex,reinterpret_cast<const UChar *>(name.data()),static_cast<int32_t>(name.size()),&status);
                check(status); i = end;
            } else {
                if (i+1 == source.size() || source[i+1] < '0' || source[i+1] > '9') throw std::runtime_error("Use \\$ for a literal dollar sign");
                while (i+1 < source.size() && source[i+1] >= '0' && source[i+1] <= '9') {
                    if (group > 1000) throw std::runtime_error("Capture number exceeds limit");
                    group = group*10+(source[++i]-'0');
                }
            }
            if (group > count) throw std::runtime_error("Unknown replacement capture");
            tokens.push_back({{},group});
        } else literal += c;
    }
    flush(); return tokens;
}
std::string searchExpression(const std::string &pattern,const DiskDocument::SearchOptions &options) {
    std::string expression = pattern;
    if (!options.regex) {
        expression.clear();
        for (char c : pattern) {
            if (std::string("\\^$.|?*+()[]{}").find(c) != std::string::npos) expression += '\\';
            expression += c;
        }
    }
    return options.wholeWord ? "(?<!\\w)(?:"+expression+")(?!\\w)" : expression;
}
}
struct DiskDocument::SearchText {
    struct Point { uint64_t unit,byte; };
    const DiskDocument &document;
    std::string path;
    uint64_t units = 0;
    std::vector<Point> points;
    mutable std::vector<Point> mapping;
    explicit SearchText(const DiskDocument &doc,std::string file) : document(doc),path(std::move(file)) {}
    ~SearchText() { std::error_code ec; fs::remove(fs::u8path(path),ec); }
    bool unitPosition(uint64_t byte,uint64_t &unit,Progress &progress,std::string &error) const {
        if (byte >= document.size()) { unit = units; return true; }
        auto it = std::upper_bound(points.begin(),points.end(),byte,[](uint64_t p,const Point &v) { return p < v.byte; });
        if (it != points.begin()) --it;
        unit = it->unit;
        return TextEncoding::scan([this](uint64_t p,size_t n,std::string &b,std::string &e) { return document.read(p,n,b,e); },
            document.size(),it->byte,document.encoding(),[&](uint32_t cp,uint64_t begin,uint64_t) {
                if (begin >= byte) return false;
                unit += cp >= 0x10000 ? 2 : 1; return true;
            },[&] { return progress.cancel.load(); },error);
    }
    bool bytePosition(uint64_t unit,uint64_t &byte,Progress &progress,std::string &error) const {
        if (unit == units) { byte = document.size(); return true; }
        if (unit > units) { error = "搜索位置超出全文。"; return false; }
        if (mapping.empty() || unit < mapping.front().unit || unit > mapping.back().unit) {
            auto it = std::upper_bound(points.begin(),points.end(),unit,[](uint64_t p,const Point &v) { return p < v.unit; });
            if (it != points.begin()) --it;
            mapping.clear();
            auto position = *it;
            const bool ok = TextEncoding::scan([this](uint64_t p,size_t n,std::string &b,std::string &e) { return document.read(p,n,b,e); },
                document.size(),position.byte,document.encoding(),[&](uint32_t cp,uint64_t begin,uint64_t end) {
                    if (position.unit >= unit && mapping.empty()) mapping.push_back({position.unit,begin});
                    position.unit += cp >= 0x10000 ? 2 : 1;
                    if (!mapping.empty()) mapping.push_back({position.unit,end});
                    return mapping.size() < 32769;
                },[&] { return progress.cancel.load(); },error);
            if (!ok) return false;
        }
        const auto it = std::lower_bound(mapping.begin(),mapping.end(),unit,[](const Point &v,uint64_t p) { return v.unit < p; });
        if (it == mapping.end() || it->unit != unit) { error = "正则匹配切开了 Unicode 字符。"; return false; }
        byte = it->byte; return true;
    }
};

std::shared_ptr<DiskDocument::SearchText> DiskDocument::prepareSearchText(Progress &progress,std::string &error) const {
    if (progress.cancel) { error = "已取消搜索准备。"; return {}; }
    if (searchText_) return searchText_;
    const auto path = (fs::u8path(directory_)/("search-utf16-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))).u8string();
    auto result = std::make_shared<SearchText>(*this,path);
    result->points.push_back({0,contentStart()});
    uint64_t stride = 32768,next = stride;
    if (!writeStreamAtomic(path,[&](const FileByteSink &sink,std::string &failure) {
        std::string block; block.reserve(PageBytes+4);
        bool emitted = true;
        auto flush = [&] {
            if (!sink(block.data(),block.size())) { failure = "全文搜索临时流写入失败。"; emitted = false; return false; }
            block.clear(); return true;
        };
        const bool scanned = TextEncoding::scan([this](uint64_t p,size_t n,std::string &b,std::string &e) { return read(p,n,b,e); },
            size_,contentStart(),encoding_,[&](uint32_t cp,uint64_t,uint64_t end) {
                auto unit = [&](uint16_t u) { block += static_cast<char>(u&255); block += static_cast<char>(u>>8); ++result->units; };
                if (cp < 0x10000) unit(static_cast<uint16_t>(cp));
                else { cp -= 0x10000; unit(0xd800+(cp>>10)); unit(0xdc00+(cp&1023)); }
                if (result->units >= next) {
                    result->points.push_back({result->units,end});
                    if (result->points.size() >= 65536) {
                        size_t write = 1;
                        for (size_t i = 2;i < result->points.size();i += 2) result->points[write++] = result->points[i];
                        result->points.resize(write); stride *= 2;
                    }
                    next = result->units+stride;
                }
                progress.bytes = end;
                return block.size() < PageBytes || flush();
            },[&] { return progress.cancel.load(); },failure);
        return scanned && emitted && flush();
    },{},error)) return {};
    if (result->units > static_cast<uint64_t>(INT64_MAX/2)) { error = "全文超过搜索引擎可寻址范围。"; return {}; }
    searchText_ = result;
    return result;
}

bool DiskDocument::searchText(const std::string &pattern,const SearchOptions &options,uint64_t start,
    SearchResult &result,Progress &progress,std::string &error,bool enumerate,size_t resultLimit) const {
    error.clear(); result = {};
    if (pattern.empty() || pattern.size() > options.memoryLimit || start > size_ || options.timeLimit < 1 ||
        options.timeLimit > 3600000 || options.rangeBegin > size_ ||
        options.rangeEnd < options.rangeBegin) {
        error = "查询、搜索范围或时间预算无效。"; return false;
    }
    FindRequest query; query.find = pattern; query.regex = options.regex; query.unicode = options.unicode;
    query.extended = options.extended; query.matchCase = options.matchCase;
    query.wholeWord = options.wholeWord; query.dotMatchesNewline = options.dotAll;
    auto run = [&](uint64_t from,bool wrapped) {
        return scanSearch(query,false,[&](const Match &match,const std::string &) {
            if (match.begin > options.rangeEnd) return false;
            if (match.begin < options.rangeBegin || match.end > options.rangeEnd) return true;
            if (enumerate) {
                ++result.count; result.found = true;
                if (resultLimit) {
                    if (result.matches.size() == resultLimit) { result.limited = true; return false; }
                    if (result.matches.size() >= options.memoryLimit/sizeof(Match)) {
                        error = "搜索结果超过内存资源预算。"; return false;
                    }
                    result.matches.push_back(match);
                }
            } else {
                const bool eligible = match.begin != options.skipBegin &&
                    (options.backwards ? (wrapped ? match.begin > start : match.begin <= start) :
                                        (wrapped ? match.begin < start : match.begin >= start));
                if (eligible) {
                    result.match = match; result.found = true; result.wrapped = wrapped; result.count = 1;
                    if (!options.backwards) return false;
                }
                if (options.backwards && !wrapped && match.begin > start) return false;
                if (!options.backwards && wrapped && match.begin >= start) return false;
            }
            return true;
        },progress,error,1024*1024,std::max(from,options.rangeBegin),!enumerate && options.backwards,options.timeLimit);
    };
    if (!run(!enumerate && !options.backwards ? start : 0,false) || !error.empty() ||
        (!enumerate && !result.found && options.wrap && !run(0,true))) { result = {}; return false; }
    return true;
}

bool DiskDocument::scanSearch(const FindRequest &request,bool replacement,
    const std::function<bool(const Match &,const std::string &)> &visit,
    Progress &progress,std::string &error,size_t replacementLimit,uint64_t start,bool overlapping,int timeLimit) const {
    if (start > size_ || timeLimit < 1 || timeLimit > 3600000) { error = "搜索范围或限时无效。"; return false; }
    PreparedSearch query;
    if (!prepareSearch(request,query,error,replacement)) return false;
    try {
        initializeIcuData();
        const auto spool = prepareSearchText(progress,error);
        if (!spool) return false;
        DiskRegexInput input(spool->path,static_cast<int64_t>(spool->units),progress,timeLimit);
        const DiskRegexIterator begin{&input,0},end{&input,input.length};
        using Results = boost::match_results<DiskRegexIterator>;
#ifdef _WIN32
        boost::basic_regex<wchar_t,boost::regex_traits<wchar_t,boost::w32_regex_traits<wchar_t>>> expression;
#else
        boost::basic_regex<wchar_t,UnicodeRegexTraits> expression;
#endif
        const bool useIcu = !request.regex || request.unicode;
        std::unique_ptr<URegularExpression,decltype(&uregex_close)> icu(nullptr,uregex_close);
        auto failed = std::make_shared<std::atomic<bool>>(false);
        UText text = UTEXT_INITIALIZER;
        struct Cleanup { UText *text; ~Cleanup() { utext_close(text); } } cleanup{&text};
        UErrorCode status = U_ZERO_ERROR;
        if (!openDiskText(&text,spool->path,input.length,failed,&status)) { check(status); return false; }
        auto names = std::make_shared<Results::named_sub_type>();
        if (useIcu) {
            SearchOptions options; options.regex = request.regex;
            const auto source = wide(searchExpression(query.find,options));
            UParseError parse{};
            const uint32_t flags = UREGEX_MULTILINE|UREGEX_ERROR_ON_UNKNOWN_ESCAPES|
                (request.matchCase ? 0 : UREGEX_CASE_INSENSITIVE)|(request.dotMatchesNewline ? UREGEX_DOTALL : 0);
            icu.reset(uregex_open(reinterpret_cast<const UChar *>(source.data()),static_cast<int32_t>(source.size()),flags,&parse,&status));
            check(status);
            uregex_setTimeLimit(icu.get(),timeLimit,&status);
            uregex_setStackLimit(icu.get(),8*1024*1024,&status);
            uregex_setMatchCallback(icu.get(),matchProgress,&progress,&status);
            uregex_setFindProgressCallback(icu.get(),findProgress,&progress,&status);
            uregex_setUText(icu.get(),&text,&status); check(status);
            for (size_t i = 0;(i = source.find(u"(?<",i)) != std::u16string::npos;++i) {
                const auto close = source.find(u'>',i+3);
                if (close == std::u16string::npos) break;
                const auto name = source.substr(i+3,close-i-3);
                UErrorCode local = U_ZERO_ERROR;
                const auto group = uregex_groupNumberFromName(icu.get(),reinterpret_cast<const UChar *>(name.data()),
                    static_cast<int32_t>(name.size()),&local);
                if (U_SUCCESS(local) && group > 0) {
                    const std::wstring wname(name.begin(),name.end());
                    names->set_name(wname.data(),wname.data()+wname.size(),group);
                }
            }
        } else {
            const auto source = wide(query.find);
            boost::regex::flag_type flags = boost::regex::normal;
            if (!request.matchCase) flags |= boost::regex::icase;
            expression.assign(prepareUnicodeRegex(std::wstring(source.begin(),source.end())),flags);
        }
        const auto replacementUnits = wide(query.replace);
        const std::wstring format(replacementUnits.begin(),replacementUnits.end());
        auto wholeWord = [&](int64_t a,int64_t b) {
            if (a == b) return false;
            const auto first = utext_next32From(&text,a),last = utext_previous32From(&text,b);
            const auto before = utext_previous32From(&text,a),after = utext_next32From(&text,b);
            if (request.regex && request.unicode)
                return searchIcuWord(first) && searchIcuWord(last) && !searchIcuWord(before) && !searchIcuWord(after);
            const auto f = searchWordClass(first),l = searchWordClass(last);
            return f && l && (before < 0 || searchWordClass(before) != f) && (after < 0 || searchWordClass(after) != l);
        };
        uint64_t startUnit = 0;
        if (!spool->unitPosition(start,startUnit,progress,error)) return false;
        int64_t position = static_cast<int64_t>(startUnit),previousEnd = -1;
        bool previousNonempty = false;
        while (position <= input.length) {
            if (progress.cancel) throw std::runtime_error("已取消目录搜索。");
            input.resetDeadline();
            Results match;
            if (useIcu) {
                if (!uregex_find64(icu.get(),position,&status)) { check(status); break; }
                const auto groups = uregex_groupCount(icu.get(),&status); check(status);
                match.set_size(static_cast<size_t>(groups)+1,begin,end); match.set_base(begin);
                for (int n = 0;n <= groups;++n) {
                    const auto a = uregex_start64(icu.get(),n,&status),b = uregex_end64(icu.get(),n,&status); check(status);
                    match.set_first(a < 0 ? end : begin+a,n);
                    match.set_second(b < 0 ? end : begin+b,n,a >= 0);
                }
                match.set_named_subs(names);
            } else {
                auto flags = boost::match_default;
                if (!request.dotMatchesNewline) flags |= boost::match_not_dot_newline;
                if (position) flags |= boost::match_prev_avail;
                if (!boost::regex_search(begin+position,end,match,expression,flags,begin)) break;
            }
            const auto a = match[0].first.position,b = match[0].second.position;
            const bool insideCrLf = a == b && a && a < input.length && input.at(a-1) == '\r' && input.at(a) == '\n';
            const bool accepted = !insideCrLf && !(!overlapping && a == b && previousNonempty && a == previousEnd) &&
                (!request.wholeWord || wholeWord(a,b));
            if (*failed) throw std::runtime_error("搜索快照读取失败。");
            if (accepted) {
                Match raw;
                if (!spool->bytePosition(a,raw.begin,progress,error) || !spool->bytePosition(b,raw.end,progress,error)) return false;
                std::string formatted = query.replace;
                if (replacement && request.regex) {
                    input.resetDeadline();
                    std::wstring output;
                    match.format(BoundedRegexOutput{&output,replacementLimit},format,boost::format_all);
                    std::string encoded;
                    encoded.reserve(output.size()*2);
                    for (const auto u : output) { encoded += static_cast<char>(u&255); encoded += static_cast<char>((u>>8)&255); }
                    if (!TextEncoding::decodeAs(encoded,"UTF-16 LE (no BOM)",formatted,error)) return false;
                }
                if (replacement && formatted.size() > replacementLimit) { error = "替换展开超过预览预算。"; return false; }
                if (!visit(raw,replacement ? formatted : std::string{})) return true;
                previousEnd = b; previousNonempty = b > a;
                if (b > a && !overlapping) { position = b; continue; }
            }
            if (a == input.length) break;
            utext_setNativeIndex(&text,a); utext_next32(&text);
            position = utext_getNativeIndex(&text);
            if (input.at(a) == '\r' && position < input.length && input.at(position) == '\n') ++position;
        }
        if (*failed) throw std::runtime_error("搜索快照读取失败。");
        if (progress.cancel) throw std::runtime_error("已取消目录搜索。");
        return true;
    } catch (const std::exception &e) { error = e.what(); return false; }
}

bool DiskDocument::replaceText(const std::string &pattern,const std::string &replacement,const SearchOptions &options,
    uint64_t &matches,Progress &progress,std::string &error,const Match *only) {
    matches = 0; error.clear();
    auto searchOptions = options; searchOptions.backwards = false; searchOptions.wrap = false; searchOptions.skipBegin = UINT64_MAX;
    SearchResult first;
    if (!searchText(pattern,searchOptions,only ? only->begin : 0,first,progress,error)) return false;
    if (!first.found || (only && (first.match.begin != only->begin || first.match.end != only->end))) return true;
    FindRequest query; query.find = pattern; query.replace = replacement;
    query.regex = options.regex; query.unicode = options.unicode; query.extended = options.extended;
    query.matchCase = options.matchCase; query.wholeWord = options.wholeWord; query.dotMatchesNewline = options.dotAll;
    uint64_t count = 0;
    std::vector<DiskChangeHistory::Edit> changes;
    const bool written = rewrite([&](const FileByteSink &sink,std::string &failure) {
        uint64_t copied = 0,outputBytes = 0;
        auto emit = [&](const std::string &bytes) {
            if (bytes.size() > UINT64_MAX-outputBytes ||
                outputBytes+bytes.size() > size_+std::min(options.growthLimit,UINT64_MAX-size_)) {
                failure = "全文替换超过增长资源预算，未发布修改。"; return false;
            }
            outputBytes += bytes.size();
            return sink(bytes.data(),bytes.size());
        };
        auto copyTo = [&](uint64_t end) {
            while (copied < end) {
                if (progress.cancel) { failure = "已取消全文替换。"; return false; }
                std::string bytes;
                if (!read(copied,static_cast<size_t>(std::min<uint64_t>(PageBytes,end-copied)),bytes,failure) ||
                    !emit(bytes)) return false;
                copied += bytes.size();
            }
            return true;
        };
        bool emitted = true;
        const bool scanned = scanSearch(query,true,[&](const Match &range,const std::string &text) {
            if (range.begin > options.rangeEnd) return false;
            if (range.begin < options.rangeBegin || range.end > options.rangeEnd) return true;
            if (++count > options.maxMatches) { failure = "全文替换超过匹配条数资源预算，未发布修改。"; emitted = false; return false; }
            std::string bytes;
            emitted = copyTo(range.begin) && encodeDiskFragment(text,encoding_,bytes,failure);
            if (emitted) {
                changes.push_back({outputBytes,range.end-range.begin,bytes.size()});
                emitted = emit(bytes);
            }
            copied = range.end;
            return emitted && !only;
        },progress,failure,options.memoryLimit,only ? only->begin : options.rangeBegin,false,options.timeLimit);
        if (!scanned || !emitted || !copyTo(size_)) return false;
        return true;
    },progress,error,{},&changes);
    if (written) matches = count;
    return written;
}

bool DiskDocument::regexReplace(const std::string &pattern,const std::string &replacement,const RegexOptions &options,
                               uint64_t &matches,Progress &progress,std::string &error) {
    error.clear(); matches = 0;
    if (pattern.empty() || pattern.size() > PageBytes || replacement.size() > PageBytes ||
        !options.maxMatches || options.maxMatches > 10000000 || options.timeLimit < 1 || options.timeLimit > 60000 ||
        options.rangeBegin > size_ || options.rangeEnd < options.rangeBegin) {
        error = "正则/替换最多 64 KiB，匹配限额 1–10000000，匹配时间限额 1–60000 毫秒。"; return false;
    }
    try {
        initializeIcuData();
        const auto source = wide(pattern); UParseError parse{}; UErrorCode status = U_ZERO_ERROR;
        const uint32_t flags = UREGEX_MULTILINE|UREGEX_ERROR_ON_UNKNOWN_ESCAPES|
            (options.matchCase ? 0 : UREGEX_CASE_INSENSITIVE)|(options.dotAll ? UREGEX_DOTALL : 0);
        std::unique_ptr<URegularExpression,decltype(&uregex_close)> regex(uregex_open(reinterpret_cast<const UChar *>(source.data()),
            static_cast<int32_t>(source.size()),flags,&parse,&status),uregex_close); check(status);
        const auto tokens = replacementTokens(replacement,regex.get());
        uregex_setTimeLimit(regex.get(),options.timeLimit,&status);
        uregex_setStackLimit(regex.get(),8*1024*1024,&status);
        uregex_setMatchCallback(regex.get(),matchProgress,&progress,&status);
        uregex_setFindProgressCallback(regex.get(),findProgress,&progress,&status); check(status);
        const auto decoded = prepareSearchText(progress,error);
        if (!decoded) return false;
        const auto units = decoded->units;
        auto failed = std::make_shared<std::atomic<bool>>(false);
        UText text = UTEXT_INITIALIZER;
        struct TextCleanup { UText *text; ~TextCleanup() { utext_close(text); } } textCleanup{&text};
        if (!openDiskText(&text,decoded->path,static_cast<int64_t>(units),failed,&status)) { check(status); throw std::runtime_error("Cannot open disk text"); }
        uregex_setUText(regex.get(),&text,&status); check(status);
        uint64_t rangeBegin = 0,rangeEnd = units;
        if (!decoded->unitPosition(options.rangeBegin,rangeBegin,progress,error) ||
            !decoded->unitPosition(std::min(options.rangeEnd,size_),rangeEnd,progress,error)) return false;
        auto findMatch = [&](bool first) {
            bool found = first ? uregex_find64(regex.get(),static_cast<int64_t>(rangeBegin),&status) : uregex_findNext(regex.get(),&status);
            check(status);
            while (found) {
                const auto begin = uregex_start64(regex.get(),0,&status),end = uregex_end64(regex.get(),0,&status); check(status);
                if (static_cast<uint64_t>(end) > rangeEnd) return false;
                if (begin != end || !begin || begin == static_cast<int64_t>(units) ||
                    utext_char32At(&text,begin) != '\n' || utext_char32At(&text,begin-1) != '\r') return true;
                found = uregex_findNext(regex.get(),&status); check(status);
            }
            return false;
        };
        bool found = findMatch(true);
        if (*failed) throw std::runtime_error("Regex disk input read failed");
        if (!found) return true;
        uint64_t count = 0;
        std::vector<DiskChangeHistory::Edit> changes;
        const bool written = rewrite([&](const FileByteSink &sink,std::string &failure) {
            uint64_t outputBytes = 0;
            auto emit = [&](const std::string &bytes) {
                outputBytes += bytes.size();
                return sink(bytes.data(),bytes.size());
            };
            auto emitRange = [&](int64_t begin,int64_t end) {
                while (begin < end) {
                    int32_t n = static_cast<int32_t>(std::min<int64_t>(32768,end-begin));
                    std::u16string part(static_cast<size_t>(n),0);
                    status = U_ZERO_ERROR;
                    extract(&text,begin,begin+n,reinterpret_cast<UChar *>(part.data()),n,&status); check(status);
                    if (part.back() >= 0xd800 && part.back() <= 0xdbff) { part.pop_back(); --n; }
                    std::string utf16,utf8,bytes;
                    for (const auto u : part) { utf16 += static_cast<char>(u&255); utf16 += static_cast<char>(u>>8); }
                    if (!TextEncoding::decodeAs(utf16,"UTF-16 LE (no BOM)",utf8,failure) ||
                        !encodeDiskFragment(utf8,encoding_,bytes,failure) || !emit(bytes)) return false;
                    begin += n;
                }
                return true;
            };
            if (bom_) { std::string bom; if (!read(0,static_cast<size_t>(bom_),bom,failure) || !emit(bom)) return false; }
            int64_t copied = 0;
            do {
                if (progress.cancel) { failure = "已取消全文替换。"; return false; }
                if (++count > options.maxMatches) { failure = "全文替换超过匹配数量限额，未发布修改。"; return false; }
                const auto begin = uregex_start64(regex.get(),0,&status),end = uregex_end64(regex.get(),0,&status); check(status);
                if (!emitRange(copied,begin)) return false;
                Match raw;
                if (!decoded->bytePosition(begin,raw.begin,progress,failure) ||
                    !decoded->bytePosition(end,raw.end,progress,failure)) return false;
                const auto replacementBegin = outputBytes;
                for (const auto &token : tokens) {
                    if (token.group >= 0) {
                        const auto a = uregex_start64(regex.get(),token.group,&status),b = uregex_end64(regex.get(),token.group,&status); check(status);
                        if (a >= 0 && !emitRange(a,b)) return false;
                    } else {
                        std::string raw,utf8,bytes;
                        for (const auto u : token.text) { raw += static_cast<char>(u&255); raw += static_cast<char>(u>>8); }
                        if (!TextEncoding::decodeAs(raw,"UTF-16 LE (no BOM)",utf8,failure) ||
                            !encodeDiskFragment(utf8,encoding_,bytes,failure) || !emit(bytes)) return false;
                    }
                }
                changes.push_back({replacementBegin,raw.end-raw.begin,outputBytes-replacementBegin});
                copied = end;
                if (options.firstOnly) break;
                found = findMatch(false);
                if (*failed) throw std::runtime_error("Regex disk input read failed");
            } while (found);
            if (!emitRange(copied,static_cast<int64_t>(units))) return false;
            return true;
        },progress,error,{},&changes);
        if (!written) return false;
        matches = count; return true;
    } catch (const std::exception &e) { error = std::string("全文正则替换失败：")+e.what(); return false; }
}
