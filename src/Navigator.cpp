#include "Navigator.h"
#include "BundledFunctions.h"
#include "AtomicFile.h"
#include "RegexTraits.h"
#include "UnicodeRegex.h"
#include <pugixml.hpp>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <functional>
#include <filesystem>
#include <limits>
#include <set>
#include <stdexcept>

std::string serializeFunctionList(const std::string &filename,const std::vector<DocumentSymbol> &symbols) {
    const auto quote = [](const std::string &text) {
        std::string escaped = "\""; const char *hex = "0123456789abcdef";
        for (unsigned char c : text) {
            if (c == '"' || c == '\\') { escaped += '\\'; escaped += char(c); }
            else if (c == '\n') escaped += "\\n";
            else if (c == '\r') escaped += "\\r";
            else if (c == '\t') escaped += "\\t";
            else if (c == '\b') escaped += "\\b";
            else if (c == '\f') escaped += "\\f";
            else if (c < 32) { escaped += "\\u00"; escaped += hex[c >> 4]; escaped += hex[c & 15]; }
            else escaped += char(c);
        }
        return escaped+"\"";
    };
    std::vector<std::string> leaves;
    std::vector<std::pair<std::string,std::vector<std::string>>> nodes;
    std::vector<const DocumentSymbol *> ordered;
    for (const auto &symbol : symbols) ordered.push_back(&symbol);
    std::stable_sort(ordered.begin(),ordered.end(),[](const auto *a,const auto *b) {
        return a->parserOrder < b->parserOrder;
    });
    for (const auto *item : ordered) {
        const auto &symbol = *item;
        if (symbol.isContainer) continue; // Class rows locate the UI node; export contains its functions.
        if (symbol.container.empty()) leaves.push_back(symbol.name);
        else {
            auto it = std::find_if(nodes.begin(),nodes.end(),[&](const auto &n) { return n.first == symbol.container; });
            if (it == nodes.end()) { nodes.push_back({symbol.container,{}}); it = std::prev(nodes.end()); }
            it->second.push_back(symbol.name);
        }
    }
    const auto array = [&](const std::vector<std::string> &names) {
        std::string text = "[";
        for (const auto &name : names) { if (text.size() != 1) text += ','; text += quote(name); }
        return text+"]";
    };
    std::string text = "{\"root\":"+quote(filename);
    if (!leaves.empty()) text += ",\"leaves\":"+array(leaves);
    if (!nodes.empty()) {
        text += ",\"nodes\":["; bool first = true;
        for (const auto &[name,functions] : nodes) {
            if (!first) text += ','; first = false;
            text += "{\"name\":"+quote(name)+",\"leaves\":"+array(functions)+"}";
        }
        text += ']';
    }
    return text+"}";
}

namespace {
using Regex = boost::basic_regex<wchar_t,UnicodeRegexTraits>;
using Clock = std::chrono::steady_clock;
struct Range { uint64_t begin = 0,end = 0; };
std::wstring wide(const std::string &text) {
    std::string bytes,error;
    if (!TextEncoding::encode(text,"UTF-16 LE (no BOM)",bytes,error)) throw std::runtime_error(error);
    std::wstring out; out.reserve(bytes.size()/2);
    for (size_t i = 0;i < bytes.size();i += 2)
        out += static_cast<wchar_t>(static_cast<unsigned char>(bytes[i])|(static_cast<unsigned char>(bytes[i+1])<<8));
    return out;
}
Regex compile(const std::string &expression,const ResourceLimits &limits,bool original = false) {
    if (expression.empty() || expression.size() > ResourceLimits::kib(limits.navigationExpressionKiB))
        throw std::runtime_error("函数列表表达式为空或超过表达式资源预算；可在设置中调整。");
    return Regex(prepareUnicodeRegex(wide(expression)),boost::regex::perl |
        (original ? boost::regex::icase : boost::regex::normal));
}
void utf8(uint32_t cp,std::string &out) {
    if (cp < 0x80) out += static_cast<char>(cp);
    else if (cp < 0x800) { out += static_cast<char>(0xc0|(cp>>6)); out += static_cast<char>(0x80|(cp&63)); }
    else if (cp < 0x10000) {
        out += static_cast<char>(0xe0|(cp>>12)); out += static_cast<char>(0x80|((cp>>6)&63)); out += static_cast<char>(0x80|(cp&63));
    } else {
        out += static_cast<char>(0xf0|(cp>>18)); out += static_cast<char>(0x80|((cp>>12)&63));
        out += static_cast<char>(0x80|((cp>>6)&63)); out += static_cast<char>(0x80|(cp&63));
    }
}
// Small documents stay in memory. Larger ones spill to an anonymous file, automatically
// removed on every exit. Regex iterators use four 64 KiB caches, independent of input size.
class Buffer {
    std::string memory_,pending_;
    FILE *file_ = nullptr;
    struct Block { uint64_t begin = UINT64_MAX,used = 0; std::array<unsigned char,65536> bytes{}; };
    // macOS worker threads have a 512 KiB stack; keep both spool caches on the heap.
    std::unique_ptr<std::array<Block,4>> blocks_ = std::make_unique<std::array<Block,4>>();
    uint64_t clock_ = 0;
    void flush() {
        if (!pending_.empty() && std::fwrite(pending_.data(),1,pending_.size(),file_) != pending_.size())
            throw std::runtime_error("无法写入函数列表缓存。");
        pending_.clear();
    }
public:
    uint64_t size = 0;
    ~Buffer() { if (file_) std::fclose(file_); }
    void append(wchar_t c) {
        if (!file_ && memory_.size() >= 1024*1024) {
            file_ = std::tmpfile();
            if (!file_) throw std::runtime_error("无法创建函数列表缓存。");
            pending_ = std::move(memory_); flush();
        }
        auto &target = file_ ? pending_ : memory_;
        target += static_cast<char>(c&255); target += static_cast<char>((c>>8)&255); ++size;
        if (file_ && pending_.size() >= 65536) flush();
    }
    void finish() {
        if (file_) { flush(); if (std::fflush(file_) != 0) throw std::runtime_error("函数列表缓存写入失败。"); }
    }
    wchar_t at(uint64_t position) {
        if (position >= size) return 0;
        if (!file_) return static_cast<unsigned char>(memory_[position*2])|(static_cast<unsigned char>(memory_[position*2+1])<<8);
        const auto begin = position/32768*32768;
        auto *block = &(*blocks_)[0];
        for (auto &candidate : *blocks_) {
            if (candidate.begin == begin) { block = &candidate; break; }
            if (candidate.used < block->used) block = &candidate;
        }
        if (block->begin != begin) {
#ifdef _WIN32
            const int seek = _fseeki64(file_,static_cast<int64_t>(begin*2),SEEK_SET);
#else
            const int seek = fseeko(file_,static_cast<off_t>(begin*2),SEEK_SET);
#endif
            const auto count = static_cast<size_t>(std::min<uint64_t>(32768,size-begin))*2;
            if (seek || std::fread(block->bytes.data(),1,count,file_) != count)
                throw std::runtime_error("无法读取函数列表缓存。");
            block->begin = begin;
        }
        block->used = ++clock_;
        const auto offset = static_cast<size_t>(position-begin)*2;
        return block->bytes[offset]|(block->bytes[offset+1]<<8);
    }
};
struct Input {
    Buffer raw,code;
    Buffer *active = &raw;
    DiskDocument::Progress &progress;
    Clock::time_point deadline;
    uint64_t checks = 0,nameBudget = 0;
    Input(DiskDocument::Progress &p,const ResourceLimits &limits) : progress(p),
        deadline(Clock::now()+std::chrono::milliseconds(limits.navigationTimeMs)),
        nameBudget(ResourceLimits::kib(limits.navigationSignatureKiB)) {}
    void check() {
        if (progress.cancel) throw std::runtime_error("已取消函数列表解析。");
        if (Clock::now() > deadline) throw std::runtime_error("函数列表解析超过时间预算；可在资源设置中调整。");
    }
    wchar_t at(uint64_t p) { if (!(checks++ & 4095)) check(); return active->at(p); }
    void checkNameLength(Range r) {
        const auto fail = [] { throw std::runtime_error("函数声明、名称或参数超过资源预算；可在设置中调整。"); };
        if (r.end < r.begin || r.end-r.begin > nameBudget) fail();
        // Up to three UTF-8 bytes per UTF-16 unit; most short names need no scan.
        if (r.end-r.begin <= nameBudget/3) return;
        uint64_t bytes = 0;
        for (auto i = r.begin;i < r.end;++i) {
            if (!(i&4095)) check();
            const auto c = raw.at(i);
            if (c >= 0xd800 && c <= 0xdbff && i+1 < r.end) { ++i; bytes += 4; }
            else bytes += c < 0x80 ? 1 : c < 0x800 ? 2 : 3;
            if (bytes > nameBudget) fail();
        }
    }
    std::string text(Range r) {
        checkNameLength(r);
        std::string out;
        for (auto i = r.begin;i < r.end;++i) {
            if (!(i&4095)) check();
            uint32_t cp = raw.at(i);
            if (cp >= 0xd800 && cp <= 0xdbff && i+1 < r.end) {
                const uint32_t low = raw.at(++i);
                cp = 0x10000+((cp-0xd800)<<10)+(low-0xdc00);
            }
            utf8(cp,out);
        }
        return out;
    }
};
struct Iterator {
    using iterator_category = std::random_access_iterator_tag;
    using value_type = wchar_t;
    using difference_type = int64_t;
    using pointer = void;
    using reference = wchar_t;
    Input *input = nullptr;
    int64_t position = 0;
    reference operator*() const { return input->at(position); }
    reference operator[](difference_type n) const { return input->at(position+n); }
    Iterator &operator++() { ++position; return *this; }
    Iterator operator++(int) { auto copy = *this; ++*this; return copy; }
    Iterator &operator--() { --position; return *this; }
    Iterator operator--(int) { auto copy = *this; --*this; return copy; }
    Iterator &operator+=(difference_type n) { position += n; return *this; }
    Iterator &operator-=(difference_type n) { position -= n; return *this; }
    friend Iterator operator+(Iterator a,difference_type n) { return a += n; }
    friend Iterator operator+(difference_type n,Iterator a) { return a += n; }
    friend Iterator operator-(Iterator a,difference_type n) { return a -= n; }
    friend difference_type operator-(Iterator a,Iterator b) { return a.position-b.position; }
    friend bool operator==(Iterator a,Iterator b) { return a.position == b.position; }
    friend bool operator!=(Iterator a,Iterator b) { return !(a == b); }
    friend bool operator<(Iterator a,Iterator b) { return a.position < b.position; }
    friend bool operator>(Iterator a,Iterator b) { return b < a; }
    friend bool operator<=(Iterator a,Iterator b) { return !(b < a); }
    friend bool operator>=(Iterator a,Iterator b) { return !(a < b); }
};
using Match = boost::match_results<Iterator>;
bool find(Input &input,const Regex &regex,uint64_t begin,uint64_t end,Match &match,uint64_t base = 0) {
    input.check();
    while (begin <= end) {
        const auto flags = begin > base ? boost::match_prev_avail : boost::match_default;
        if (!boost::regex_search(Iterator{&input,static_cast<int64_t>(begin)},Iterator{&input,static_cast<int64_t>(end)},
            match,regex,flags,Iterator{&input,static_cast<int64_t>(base)})) return false;
        if (match[0].first != match[0].second) return true;
        // The original function-list search omits EMPTYMATCH flags. Advance a
        // Unicode scalar after an empty result, even if another branch could
        // produce a nonempty match at the same position.
        begin = static_cast<uint64_t>(match[0].second.position);
        if (begin >= end) return false;
        const auto c = input.at(begin++);
        if (c >= 0xd800 && c <= 0xdbff && begin < end) {
            const auto low = input.at(begin);
            if (low >= 0xdc00 && low <= 0xdfff) ++begin;
        }
        input.check();
    }
    return false;
}
Range range(const Match &m,unsigned group = 0) {
    return {static_cast<uint64_t>(m[group].first.position),static_cast<uint64_t>(m[group].second.position)};
}
std::string languageName(std::string language) {
    if (language == "c" || language == "c++" || language == "objc" || language == "objective-c") return "cpp";
    if (language == "js" || language == "typescript" || language == "ts" || language == "jsx" || language == "tsx") return "javascript";
    if (language == "php") return "phpscript";
    if (language == "c#" || language == "cs") return "csharp";
    if (language == "sh" || language == "shell") return "bash";
    if (language == "golang") return "go";
    return language;
}
// One forward pass; offsets never move. A comment/string spanning cache boundaries
// stays masked. Used by both navigation and completion's source-code view.
template<class Get,class Put>
void maskCode(uint64_t size,const std::string &language,Get get,Put put) {
    const auto lang = languageName(language);
    const bool hash = lang == "python" || lang == "bash" || lang == "ruby" || lang == "perl" ||
        lang == "phpscript" || lang == "r" || lang == "powershell";
    const bool sql = lang == "sql", lua = lang == "lua", vb = lang == "vb" || lang == "vbscript";
    auto at = [&](uint64_t i) -> wchar_t { return i < size ? get(i) : 0; };
    auto emit = [&](uint64_t i,bool hidden) { const auto c = at(i); put(i,hidden && c != '\r' && c != '\n' ? L' ' : c); };
    enum { Code,Line,Block,Quote,LongLua,RawCpp,RawRust } state = Code;
    wchar_t quote = 0;
    bool triple = false;
    unsigned blockDepth = 0;
    std::wstring terminator;
    auto matches = [&](uint64_t i,const std::wstring &s) {
        for (size_t k = 0;k < s.size();++k) if (at(i+k) != s[k]) return false;
        return true;
    };
    for (uint64_t i = 0;i < size;++i) {
        const auto c = at(i),next = at(i+1);
        if (state == Line) { emit(i,true); if (c == '\r' || c == '\n') state = Code; }
        else if (state == Block) {
            emit(i,true);
            if (c == '*' && next == '/') { emit(++i,true); if (!--blockDepth) state = Code; }
            else if ((lang == "rust" || lang == "swift" || lang == "kotlin") && c == '/' && next == '*') {
                emit(++i,true); ++blockDepth;
            }
        } else if (state == LongLua || state == RawCpp || state == RawRust) {
            emit(i,true);
            if (matches(i,terminator)) {
                for (size_t k = 1;k < terminator.size();++k) emit(++i,true);
                state = Code;
            }
        } else if (state == Quote) {
            emit(i,true);
            if (c == '\\' && quote != '`' && !sql && !vb && i+1 < size) emit(++i,true);
            else if (c == quote) {
                if ((sql || vb) && next == quote) emit(++i,true);
                else if (!triple) state = Code;
                else if (next == quote && at(i+2) == quote) { emit(++i,true); emit(++i,true); state = Code; triple = false; }
            }
        } else {
            uint64_t luaStart = i;
            if (lua && c == '-' && next == '-') luaStart += 2;
            if (lua && at(luaStart) == '[') {
                auto end = luaStart+1;
                while (end < size && at(end) == '=') ++end;
                if (at(end) == '[') {
                    terminator = L"]"+std::wstring(static_cast<size_t>(end-luaStart-1),L'=')+L"]";
                    state = LongLua; while (i < end) emit(i++,true); emit(i,true); continue;
                }
            }
            if (lang == "cpp" && c == 'R' && next == '"') {
                auto end = i+2; std::wstring delimiter;
                while (end < size && end-i <= 18 && at(end) != '(' && at(end) != '\n') delimiter += at(end++);
                if (at(end) == '(') {
                    terminator = L")"+delimiter+L"\""; state = RawCpp;
                    while (i < end) emit(i++,true); emit(i,true); continue;
                }
            }
            if (lang == "rust" && c == 'r' && (next == '#' || next == '"')) {
                auto end = i+1; while (at(end) == '#' && end-i < 256) ++end;
                if (at(end) == '"') {
                    terminator = L"\""+std::wstring(static_cast<size_t>(end-i-1),L'#'); state = RawRust;
                    while (i < end) emit(i++,true); emit(i,true); continue;
                }
            }
            if ((hash && c == '#') || (vb && c == '\'') || (c == '/' && next == '/' && !sql) ||
                ((lua || sql || lang == "haskell") && c == '-' && next == '-')) {
                state = Line; emit(i,true);
            } else if (c == '/' && next == '*') {
                state = Block; blockDepth = 1; emit(i,true); emit(++i,true);
            } else if (c == '"' || c == '\'' || c == '`') {
                // Rust lifetimes and C++ digit separators are not character strings.
                if ((lang == "rust" && c == '\'' && next != '\\' && at(i+2) != '\'') ||
                    (lang == "cpp" && c == '\'' && i && at(i-1) >= '0' && at(i-1) <= '9')) {
                    emit(i,false); continue;
                }
                quote = c; state = Quote; emit(i,true);
                if ((lang == "python" || lang == "kotlin" || lang == "swift" || lang == "java") &&
                    next == c && at(i+2) == c) { triple = true; emit(++i,true); emit(++i,true); }
            } else emit(i,false);
        }
    }
}
FunctionParser builtin(const std::string &language) {
    const auto lang = languageName(language);
    FunctionParser p;
    auto add = [&](const std::string &expression,unsigned capture = 1) { p.functions.push_back({expression,{},{},capture}); };
    if (lang == "markdown") add(R"((?m)^[ \t]{0,3}#{1,6}[ \t]+([^\r\n]+))");
    else if (lang == "go") {
        add(R"(\bfunc[ \t]+(?:\([^()\r\n]*\)[ \t]*)?([\w]+)[ \t]*(?:\[[^\]\r\n]*\])?[ \t]*\()");
        add(R"(\btype[ \t]+([\w]+)[ \t]+(?:struct|interface)\b)");
    } else if (lang == "kotlin") {
        add(R"(\b(?:class|interface|object|typealias)[ \t]+([\w]+))");
        add(R"(\bfun[ \t]+(?:<[^>\r\n]+>[ \t]*)?(?:[\w<>?.]+\.)?([\w]+)[ \t]*\()");
    } else if (lang == "swift") {
        add(R"(\b(?:func|class|struct|enum|protocol|extension|typealias)[ \t]+([\w]+))");
    } else if (lang == "r") add(R"((?m)^[ \t]*([\w.]+)[ \t]*(?:<-|=)[ \t]*function[ \t]*\()");
    else if (lang == "matlab" || lang == "octave") add(R"((?m)^[ \t]*(?:function[ \t]+(?:\[[^\]\r\n]*\][ \t]*=|[\w]+[ \t]*=)?[ \t]*|classdef[ \t]+)([\w]+))");
    return p;
}
struct CompiledFunction {
    Regex main;
    std::vector<Regex> names,classes;
    unsigned capture;
    explicit CompiledFunction(const FunctionRule &rule,const ResourceLimits &limits,bool original)
        : main(compile(rule.expression,limits,original)),capture(rule.capture) {
        for (const auto &e : rule.names) names.push_back(compile(e,limits,original));
        for (const auto &e : rule.classes) classes.push_back(compile(e,limits,original));
    }
};
bool extract(Input &input,Range &r,const std::vector<Regex> &expressions) {
    for (const auto &e : expressions) {
        Match m;
        if (!find(input,e,r.begin,r.end,m,r.begin)) return false;
        r = range(m);
    }
    return r.end > r.begin;
}
struct LocatedSymbol { DocumentSymbol symbol; uint64_t unit; };
bool inRanges(uint64_t position,const std::vector<Range> &ranges) {
    return std::any_of(ranges.begin(),ranges.end(),[&](const auto &r) {
        return position >= r.begin && position < r.end;
    });
}
std::vector<Range> invertRanges(Input &input,const std::vector<Range> &source,Range extent) {
    std::vector<Range> result;
    if (source.empty()) { result.push_back(extent); return result; }
    // Original ranges exclude one source character on each side of a zone.
    // Keep those boundaries at Unicode scalars in the UTF-16 regex buffer.
    const auto before = [&](uint64_t at) {
        if (!at) return uint64_t(0);
        --at;
        const auto c = input.raw.at(at);
        if (c >= 0xdc00 && c <= 0xdfff && at) --at;
        return at;
    };
    const auto after = [&](uint64_t at) {
        if (at >= input.raw.size) return input.raw.size;
        const auto c = input.raw.at(at++);
        if (c >= 0xd800 && c <= 0xdbff && at < input.raw.size) ++at;
        return at;
    };
    if (extent.begin < source.front().begin) result.push_back({extent.begin,before(source.front().begin)});
    for (size_t n = 1;n < source.size();++n) {
        const auto begin = after(source[n-1].end),end = before(source[n].begin);
        if (begin < end) result.push_back({begin,end});
    }
    const auto begin = after(source.back().end);
    if (begin < extent.end) result.push_back({begin,extent.end});
    return result;
}
void originalSymbols(Input &input,const FunctionParser &parser,const ResourceLimits &limits,
    std::vector<LocatedSymbol> &found) {
    std::vector<Range> comments;
    if (!parser.comments.empty()) {
        const auto expression = compile(parser.comments,limits,true);
        Match match; uint64_t cursor = 0;
        while (cursor < input.raw.size && find(input,expression,cursor,input.raw.size,match)) {
            if (comments.size() >= static_cast<size_t>(limits.navigationRanges))
                throw std::runtime_error("函数列表注释数超过区间预算；可在设置中调整。");
            comments.push_back(range(match)); cursor = comments.back().end;
        }
    }
    auto add = [&](Range name,const std::string &container) {
        if (found.size() >= static_cast<size_t>(limits.navigationSymbols))
            throw std::runtime_error("函数列表结果超过数量预算；可在设置中调整。");
        DocumentSymbol symbol{name.begin == UINT64_MAX ? std::string() : input.text(name),0,0,container,false};
        symbol.parserOrder = found.size();
        found.push_back({std::move(symbol),name.begin});
    };
    auto functions = [&](const CompiledFunction &rule,Range scope,const std::string &parent,bool filter) {
        Match match; auto cursor = scope.begin;
        while (cursor < scope.end && find(input,rule.main,cursor,scope.end,match,scope.begin)) {
            const auto definition = range(match); cursor = definition.end;
            // functionParser.cpp deliberately omits a definition ending at the scope's end.
            if (definition.end == scope.end) break;
            input.checkNameLength(definition);
            Range name{UINT64_MAX,UINT64_MAX},className = name;
            std::string container;
            if (rule.names.empty() && rule.classes.empty()) name = definition;
            else {
                auto extracted = definition;
                if (!rule.names.empty() && extract(input,extracted,rule.names)) name = extracted;
                if (!parent.empty()) container = parent;
                else if (!rule.classes.empty()) {
                    extracted = definition;
                    if (extract(input,extracted,rule.classes)) {
                        className = extracted; container = input.text(extracted);
                    }
                }
            }
            if (name.begin == UINT64_MAX && className.begin == UINT64_MAX) continue;
            if (filter && (inRanges(name.begin,comments) || inRanges(className.begin,comments))) continue;
            add(name,container);
        }
    };
    for (const auto &rule : parser.classes) {
        const auto main = compile(rule.expression,limits,true);
        std::vector<Regex> names;
        for (const auto &e : rule.names) names.push_back(compile(e,limits,true));
        std::vector<CompiledFunction> methods;
        for (const auto &f : rule.functions) methods.emplace_back(f,limits,true);
        std::unique_ptr<Regex> delimiters,opening;
        if (!rule.open.empty()) {
            delimiters = std::make_unique<Regex>(compile("("+rule.open+"|"+rule.close+")",limits,true));
            opening = std::make_unique<Regex>(compile(rule.open,limits,true));
        }
        auto classes = [&](Range scope,std::vector<Range> &scanned) {
            Match match; auto cursor = scope.begin;
            while (cursor < scope.end && find(input,main,cursor,scope.end,match,scope.begin)) {
                const auto header = range(match);
                auto name = header;
                const auto parent = !names.empty() && extract(input,name,names) ? input.text(name) : std::string();
                auto end = header.end;
                if (delimiters && end < input.raw.size) {
                    Match delimiter,openMatch; auto at = header.end; size_t depth = 1; bool closed = false;
                    while (at < input.raw.size && find(input,*delimiters,at,input.raw.size,delimiter)) {
                        const auto r = range(delimiter);
                        if (!inRanges(r.begin,comments)) {
                            if (find(input,*opening,r.begin,r.end,openMatch,r.begin)) ++depth;
                            else if (!--depth) { end = r.end; closed = true; break; }
                        }
                        at = r.end;
                    }
                    // An unmatched body returns the header end in the original parser.
                    if (!closed) end = header.end;
                }
                if (end > scope.end) break;
                if (scanned.size() >= static_cast<size_t>(limits.navigationRanges))
                    throw std::runtime_error("函数列表类数超过区间预算；可在设置中调整。");
                scanned.push_back({header.begin,end});
                if (end == scope.end) break;
                if (!inRanges(header.begin,comments))
                    for (const auto &method : methods) functions(method,{header.begin,end},parent,true);
                cursor = end;
            }
        };
        std::vector<Range> scanned;
        if (parser.functions.empty()) {
            for (const auto &scope : invertRanges(input,comments,{0,input.raw.size})) classes(scope,scanned);
        } else {
            classes({0,input.raw.size},scanned);
            const auto firstLevel = scanned;
            for (const auto &scope : firstLevel) { std::vector<Range> ignored; classes(scope,ignored); }
            for (const auto &scope : invertRanges(input,scanned,{0,input.raw.size}))
                for (const auto &f : parser.functions) functions(CompiledFunction(f,limits,true),scope,{},true);
        }
    }
    if (parser.classes.empty())
        for (const auto &scope : invertRanges(input,comments,{0,input.raw.size}))
            for (const auto &f : parser.functions) functions(CompiledFunction(f,limits,true),scope,{},false);
}
NavigationResult parse(const TextEncoding::ByteReader &read,uint64_t bytes,uint64_t start,const std::string &encoding,
    const std::string &language,DiskDocument::Progress &progress,const FunctionParser *custom,const ResourceLimits &limits) {
    NavigationResult result;
    try {
        FunctionParser parser;
        if (custom) parser = *custom;
        else {
            const auto &xml = bundledFunctionRule(language);
            std::string error;
            if (xml.empty()) parser = builtin(language);
            else if (!parseFunctionParser(xml,parser,error,limits)) throw std::runtime_error(error);
        }
        if (parser.functions.empty() && parser.classes.empty()) return result;
        Input input(progress,limits);
        std::string error;
        if (!TextEncoding::scan(read,bytes,start,encoding,[&](uint32_t cp,uint64_t,uint64_t end) {
            input.check();
            const uint64_t units = cp > 0xffff ? 2 : 1;
            if ((input.raw.size+units) > ResourceLimits::mib(limits.navigationDiskMiB)/4)
                throw std::runtime_error("函数列表缓存超过磁盘预算；可在资源设置中调整。");
            if (cp <= 0xffff) input.raw.append(cp);
            else { cp -= 0x10000; input.raw.append(0xd800+(cp>>10)); input.raw.append(0xdc00+(cp&1023)); }
            progress.bytes = end; return true;
        },[&] { return progress.cancel.load(); },error)) throw std::runtime_error(error);
        input.raw.finish();
        if (!custom && !parser.originalRegex && languageName(language) != "markdown") {
            maskCode(input.raw.size,language,[&](uint64_t i) { return input.at(i); },
                [&](uint64_t,wchar_t c) { input.code.append(c); });
            input.code.finish(); input.active = &input.code;
        } else if (!parser.originalRegex && !parser.comments.empty()) {
            const auto comments = compile(parser.comments,limits,parser.originalRegex);
            Match m; uint64_t cursor = 0; size_t count = 0;
            // Mask comments as they are found: no per-comment allocation.
            while (cursor < input.raw.size && find(input,comments,cursor,input.raw.size,m)) {
                if (++count > static_cast<size_t>(limits.navigationRanges)) throw std::runtime_error("函数列表注释数超过区间预算。");
                const auto r = range(m);
                while (cursor < r.begin) input.code.append(input.raw.at(cursor++));
                while (cursor < r.end) {
                    const auto c = input.raw.at(cursor++); input.code.append(c == '\r' || c == '\n' ? c : L' ');
                }
            }
            while (cursor < input.raw.size) { input.check(); input.code.append(input.raw.at(cursor++)); }
            input.code.finish(); input.active = &input.code;
        }
        std::vector<LocatedSymbol> found;
        if (parser.originalRegex) originalSymbols(input,parser,limits,found);
        else {
        std::set<uint64_t> positions;
        const std::set<std::string> controls = {"if","for","while","switch","catch","with","synchronized","using","lock",
            "return","sizeof","alignof","decltype","static_assert","requires"};
        auto add = [&](Range r,const std::string &container,bool isContainer = false) {
            if (r.end <= r.begin) return;
            auto name = input.text(r);
            if (!custom && !parser.originalRegex && controls.count(name)) return;
            if (!positions.insert(r.begin).second) return;
            if (found.size() >= static_cast<size_t>(limits.navigationSymbols))
                throw std::runtime_error("函数列表结果超过数量预算；可在资源设置中调整。");
            found.push_back({{std::move(name),0,0,container,isContainer},r.begin});
        };
        struct Scope { Range range; std::string name; std::vector<CompiledFunction> functions; };
        std::vector<Scope> scopes;
        for (const auto &rule : parser.classes) {
            const auto main = compile(rule.expression,limits,parser.originalRegex);
            std::vector<Regex> names; for (const auto &e : rule.names) names.push_back(compile(e,limits,parser.originalRegex));
            std::unique_ptr<Regex> delimiters;
            if (!rule.open.empty()) {
                compile(rule.open,limits); compile(rule.close,limits);
                delimiters = std::make_unique<Regex>(compile("("+rule.open+")|("+rule.close+")",limits,parser.originalRegex));
            }
            // Separate regexes avoid capture numbering dependencies in user expressions.
            std::unique_ptr<Regex> opening;
            if (delimiters) opening = std::make_unique<Regex>(compile(rule.open,limits,parser.originalRegex));
            Match m; uint64_t cursor = 0;
            while (cursor < input.raw.size && find(input,main,cursor,input.raw.size,m)) {
                const auto header = range(m); cursor = std::max(header.end,header.begin+1);
                auto extent = header,name = header;
                if (!extract(input,name,names)) continue;
                if (delimiters) {
                    Match delimiter,openMatch; uint64_t at = header.begin; int64_t depth = 0; bool entered = false,closed = false;
                    while (at < input.raw.size && find(input,*delimiters,at,input.raw.size,delimiter)) {
                        const auto r = range(delimiter);
                        if (find(input,*opening,r.begin,r.end,openMatch,r.begin) && range(openMatch).begin == r.begin) {
                            ++depth; entered = true;
                        } else if (entered && !--depth) { extent.end = r.end; closed = true; break; }
                        at = r.end;
                    }
                    if (!closed) extent.end = input.raw.size;
                }
                if (scopes.size() >= static_cast<size_t>(limits.navigationRanges))
                    throw std::runtime_error("函数列表类数超过区间预算。");
                Scope scope{extent,input.text(name),{}};
                for (const auto &f : rule.functions) scope.functions.emplace_back(f,limits,parser.originalRegex);
                add(name,{},true); scopes.push_back(std::move(scope));
            }
        }
        std::sort(scopes.begin(),scopes.end(),[](const auto &a,const auto &b) { return a.range.begin < b.range.begin; });
        auto owner = [&](uint64_t position) -> const Scope * {
            const Scope *best = nullptr;
            for (const auto &s : scopes) {
                if (s.range.begin > position) break;
                if (position < s.range.end && (!best || s.range.begin >= best->range.begin)) best = &s;
            }
            return best;
        };
        auto functions = [&](const CompiledFunction &rule,Range scope,const Scope *parent) {
            Match m; auto cursor = scope.begin;
            while (cursor < scope.end && find(input,rule.main,cursor,scope.end,m,scope.begin)) {
                const auto definition = range(m); cursor = std::max(definition.end,definition.begin+1);
                input.checkNameLength(definition);
                if (rule.capture >= m.size() || !m[rule.capture].matched) continue;
                auto name = range(m,rule.capture);
                if (!extract(input,name,rule.names) || owner(name.begin) != parent) continue;
                auto container = parent ? parent->name : std::string();
                if (!rule.classes.empty()) {
                    auto className = definition;
                    if (extract(input,className,rule.classes)) container = input.text(className);
                }
                add(name,container);
            }
        };
        for (const auto &s : scopes) for (const auto &f : s.functions) functions(f,s.range,&s);
        for (const auto &f : parser.functions) functions(CompiledFunction(f,limits,parser.originalRegex),{0,input.raw.size},nullptr);
        }
        std::sort(found.begin(),found.end(),[](const auto &a,const auto &b) { return a.unit < b.unit; });
        // A second scalar pass maps all names at once. CR, LF, CRLF, BOMs, surrogate pairs
        // and non-round-trippable legacy byte aliases preserve exact original positions.
        size_t next = 0; uint64_t unit = 0,line = 0; bool cr = false;
        if (!TextEncoding::scan(read,bytes,start,encoding,[&](uint32_t cp,uint64_t begin,uint64_t) {
            input.check();
            while (next < found.size() && found[next].unit <= unit) {
                found[next].symbol.position = begin; found[next].symbol.line = line; ++next;
            }
            if (next == found.size()) return false;
            if (cp == '\r') { ++line; cr = true; }
            else { if (cp == '\n' && !cr) ++line; cr = false; }
            unit += cp > 0xffff ? 2 : 1; return true;
        },[&] { return progress.cancel.load(); },error)) throw std::runtime_error(error);
        input.check();
        for (auto &symbol : found) result.symbols.push_back(std::move(symbol.symbol));
    } catch (const std::exception &e) {
        result.symbols.clear(); result.error = e.what(); result.cancelled = progress.cancel;
    }
    return result;
}
std::vector<std::string> expressions(pugi::xml_node parent,const ResourceLimits &limits) {
    std::vector<std::string> result;
    for (auto node : parent.children()) {
        const std::string name = node.name();
        if (name != "nameExpr" && name != "funcNameExpr")
            throw std::runtime_error("不支持的名称提取节点："+name);
        const std::string expression = node.attribute("expr").value(); compile(expression,limits); result.push_back(expression);
    }
    return result;
}
FunctionRule functionRule(pugi::xml_node node,const ResourceLimits &limits) {
    FunctionRule rule; rule.expression = node.attribute("mainExpr").value(); compile(rule.expression,limits);
    rule.names = expressions(node.child("functionName"),limits); rule.classes = expressions(node.child("className"),limits);
    for (auto child : node.children()) {
        const std::string name = child.name();
        if (name != "functionName" && name != "className") throw std::runtime_error("不支持的函数节点："+name);
    }
    return rule;
}
}
bool parseFunctionParser(const std::string &xml,FunctionParser &parser,std::string &error,const ResourceLimits &limits) {
    try {
        if (!validateResourceLimits(limits) || xml.size() > ResourceLimits::mib(limits.navigationXmlMiB))
            throw std::runtime_error("函数列表 XML 超过资源预算；可在设置中调整。");
        if (xml.find("<!DOCTYPE") != std::string::npos) throw std::runtime_error("函数列表 XML 不支持外部文档类型。");
        pugi::xml_document document;
        // The original parser files embed (?x) regex comments in multiline attributes.
        // XML whitespace conversion would turn the first '#' comment into the rest of
        // the expression. Preserve physical newlines while still decoding XML entities.
        const auto loaded = document.load_buffer(xml.data(),xml.size(),pugi::parse_default & ~pugi::parse_wconv_attribute);
        if (!loaded) throw std::runtime_error(std::string("函数列表 XML 无效：")+loaded.description());
        const auto list = document.child("NotepadPlus").child("functionList");
        const auto node = list.child("parser");
        if (!node || node.next_sibling("parser")) throw std::runtime_error("请选择包含一个 parser 的函数列表 XML。");
        FunctionParser value;
        value.originalRegex = true;
        value.id = node.attribute("id").value(); value.displayName = node.attribute("displayName").value();
        value.comments = node.attribute("commentExpr").value();
        if (!value.comments.empty()) compile(value.comments,limits);
        for (auto child : node.children()) {
            const std::string name = child.name();
            if (name == "function") value.functions.push_back(functionRule(child,limits));
            else if (name == "classRange") {
                FunctionClassRule rule;
                rule.expression = child.attribute("mainExpr").value(); compile(rule.expression,limits);
                rule.open = child.attribute("openSymbole").value(); rule.close = child.attribute("closeSymbole").value();
                if (rule.open.empty() != rule.close.empty()) throw std::runtime_error("classRange 需要同时提供 openSymbole 和 closeSymbole。");
                if (!rule.open.empty()) { compile(rule.open,limits); compile(rule.close,limits); }
                rule.names = expressions(child.child("className"),limits);
                for (auto f : child.children()) {
                    if (std::string(f.name()) == "function") rule.functions.push_back(functionRule(f,limits));
                    else if (std::string(f.name()) != "className") throw std::runtime_error("不支持的类范围节点："+std::string(f.name()));
                }
                value.classes.push_back(std::move(rule));
            } else throw std::runtime_error("不支持的解析器节点："+name);
        }
        if (value.classes.empty() && value.functions.empty()) throw std::runtime_error("解析器没有函数或类规则。");
        parser = std::move(value); error.clear(); return true;
    } catch (const std::exception &e) { error = e.what(); return false; }
}
bool loadFunctionParser(const std::string &path,FunctionParser &parser,std::string &error,const ResourceLimits &limits) {
    std::string xml;
    return readFileBounded(path,ResourceLimits::mib(limits.navigationXmlMiB),xml,error) && parseFunctionParser(xml,parser,error,limits);
}
NavigationResult parseDocumentSymbols(const std::string &text,const std::string &language,
    const FunctionParser *parser,const ResourceLimits &limits,const std::atomic<bool> *cancel) {
    DiskDocument::Progress progress; progress.cancel.external = cancel;
    return parse([&](uint64_t p,size_t n,std::string &b,std::string &) { b = text.substr(static_cast<size_t>(p),n); return true; },
        text.size(),0,"UTF-8",language,progress,parser,limits);
}
NavigationResult parseDocumentSymbols(const DiskDocument &document,const std::string &language,
    DiskDocument::Progress &progress,const FunctionParser *parser,const ResourceLimits &limits) {
    return parse([&](uint64_t p,size_t n,std::string &b,std::string &e) { return document.read(p,n,b,e); },
        document.size(),document.contentStart(),document.encoding(),language,progress,parser,limits);
}
NavigationJob::NavigationJob(std::string text,std::string language,std::shared_ptr<const FunctionParser> parser,ResourceLimits limits) {
    worker_ = std::thread([this,text=std::move(text),language=std::move(language),parser=std::move(parser),limits] {
        result_ = parseDocumentSymbols(text,language,parser.get(),limits,&progress.cancel.value); done_ = true;
    });
}
NavigationJob::NavigationJob(std::unique_ptr<DiskDocument> document,std::string language,
    std::shared_ptr<const FunctionParser> parser,ResourceLimits limits) {
    worker_ = std::thread([this,document=std::move(document),language=std::move(language),parser=std::move(parser),limits] {
        result_ = parseDocumentSymbols(*document,language,progress,parser.get(),limits); done_ = true;
    });
}
NavigationJob::~NavigationJob() { cancel(); if (worker_.joinable()) worker_.join(); }
std::vector<DocumentSymbol> documentSymbols(const std::string &text,const std::string &language) {
    return parseDocumentSymbols(text,language).symbols;
}
std::string documentCode(const std::string &text,const std::string &language) {
    auto code = text;
    maskCode(text.size(),language,[&](uint64_t i) { return static_cast<wchar_t>(static_cast<unsigned char>(text[i])); },
        [&](uint64_t i,wchar_t c) { code[i] = static_cast<char>(c); });
    return code;
}
bool visitDocumentCode(const TextEncoding::ByteReader &read,uint64_t size,const std::string &language,
    const std::function<void(uint64_t,unsigned char)> &visit,DiskDocument::Progress &progress,
    const ResourceLimits &limits,std::string &error) {
    const auto deadline = Clock::now()+std::chrono::milliseconds(limits.completionTimeMs);
    uint64_t begin = UINT64_MAX; std::string block;
    auto get = [&](uint64_t position) -> wchar_t {
        if ((position & 4095) == 0) {
            if (progress.cancel) throw std::runtime_error("已取消全文补全。");
            if (Clock::now() > deadline) throw std::runtime_error("全文补全超过时间预算。");
        }
        if (begin == UINT64_MAX || position < begin || position-begin >= block.size()) {
            // Small look-behind avoids cache thrashing when delimiters straddle blocks.
            begin = position > 512 ? position-512 : 0;
            const auto count = static_cast<size_t>(std::min<uint64_t>(65536,size-begin));
            if (!read(begin,count,block,error) || block.size() != count) throw std::runtime_error(error.empty() ? "全文补全读取不完整。" : error);
        }
        return static_cast<unsigned char>(block[static_cast<size_t>(position-begin)]);
    };
    try {
        progress.bytes = 0;
        maskCode(size,language,get,[&](uint64_t position,wchar_t c) {
            visit(position,static_cast<unsigned char>(c)); progress.bytes = position+1;
        });
        return true;
    } catch (const std::exception &e) { error = e.what(); return false; }
}
std::string navigationLanguage(const std::string &path,const std::string &lexer,const std::string &custom) {
    if (!custom.empty()) return "udl:"+custom;
    auto extension = std::filesystem::u8path(path).extension().u8string();
    for (auto &c : extension) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c-'A'+'a');
    static const std::pair<const char *,const char *> types[] = {
        {".c","c"},{".js","javascript"},{".jsx","javascript"},{".ts","typescript"},{".tsx","typescript"},
        {".java","java"},{".cs","csharp"},{".go","go"},{".kt","kotlin"},{".kts","kotlin"},
        {".swift","swift"},{".php","phpscript"},{".rs","rust"},{".py","python"},
        {".rb","ruby"},{".lua","lua"},{".pl","perl"},{".pm","perl"},{".r","r"},
        {".ps1","powershell"},{".psm1","powershell"},{".vb","vb"},{".vbs","vbscript"},
        {".sql","sql"},{".pas","pascal"},{".f","f77"},{".f90","fortran"},
        {".mm","objc"},{".rc","rc"},{".asp","asp"},{".jsp","jsp"},{".scm","scheme"},
        {".json5","json5"},{".as","actionscript"},{".ini","ini"},{".properties","props"},
        {".htm","html"},{".html","html"},{".nfo","nfo"},
        {".md","markdown"},{".markdown","markdown"}
    };
    for (const auto &[suffix,language] : types) if (extension == suffix) return language;
    return lexer;
}
