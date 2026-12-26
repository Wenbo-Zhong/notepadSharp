#include "VisualDecorations.h"
#include <algorithm>
#include <cctype>
#include <unicode/utf8.h>
#include <unicode/uchar.h>

namespace {
std::string lower(std::string value) {
    for (auto &c : value) if (static_cast<unsigned char>(c) < 128) c = char(std::tolower(static_cast<unsigned char>(c)));
    return value;
}
std::pair<intptr_t,intptr_t> visibleRange(const DecorationSend &send) {
    const auto first = send(SCI_DOCLINEFROMVISIBLE,send(SCI_GETFIRSTVISIBLELINE,0,0),0);
    const auto last = send(SCI_DOCLINEFROMVISIBLE,send(SCI_GETFIRSTVISIBLELINE,0,0)+send(SCI_LINESONSCREEN,0,0)+1,0);
    const auto start = std::max<intptr_t>(0,send(SCI_POSITIONFROMLINE,first,0));
    const auto end = last < 0 ? send(SCI_GETLENGTH,0,0) : send(SCI_POSITIONFROMLINE,last+1,0);
    return {start,end < start ? send(SCI_GETLENGTH,0,0) : end};
}
std::string rangeText(const DecorationSend &send,intptr_t start,intptr_t end) {
    std::string text(static_cast<size_t>(end-start)+1,0);
    Sci_TextRangeFull range{{start,end},text.data()};
    send(SCI_GETTEXTRANGEFULL,0,reinterpret_cast<intptr_t>(&range)); text.resize(size_t(end-start)); return text;
}
struct Tag {
    uint64_t begin = 0,end = 0,nameEnd = 0;
    std::string name;
    bool close = false,self = false;
    std::vector<DecorationRange> attributes;
};
class TagScanner {
    const TextEncoding::ByteReader &read_;
    uint64_t size_,start_ = UINT64_MAX;
    std::string bytes_;
    DiskDocument::Progress &progress_;
    std::string &error_;
    uint64_t budget_;
    bool nonHtml_,html_;
    std::string rawText_;
public:
    uint64_t position = 0;
    TagScanner(const TextEncoding::ByteReader &read,uint64_t size,DiskDocument::Progress &progress,
        std::string &error,uint64_t budget,bool nonHtml,bool html)
        : read_(read),size_(size),progress_(progress),error_(error),budget_(budget),nonHtml_(nonHtml),html_(html) {}
    int at(uint64_t p) {
        if (p >= size_ || !error_.empty()) return -1;
        if (start_ == UINT64_MAX || p < start_ || p-start_ >= bytes_.size()) {
            if (progress_.cancel) { error_ = "已取消标签匹配。"; return -1; }
            start_ = p;
            const auto count = size_t(std::min<uint64_t>(65536,size_-p));
            if (!read_(p,count,bytes_,error_) || bytes_.size() != count) {
                if (error_.empty()) error_ = "标签匹配读取不完整。"; return -1;
            }
            progress_.bytes += bytes_.size();
        }
        return static_cast<unsigned char>(bytes_[size_t(p-start_)]);
    }
    bool starts(uint64_t p,const char *text) {
        for (; *text;++text,++p) if (at(p) != static_cast<unsigned char>(*text)) return false;
        return true;
    }
    void skip(const char *end) {
        for (;position < size_ && error_.empty();++position)
            if (starts(position,end)) { position += std::char_traits<char>::length(end); return; }
    }
    static bool space(int c) { return c >= 0 && std::isspace(static_cast<unsigned char>(c)); }
    static bool nameChar(int c) { return c >= 128 || (c >= 0 && (std::isalnum(c) || c == '_' || c == ':' || c == '-' || c == '.')); }
    bool next(Tag &tag) {
        while (position < size_ && error_.empty()) {
            if (!rawText_.empty()) {
                const auto close = "</"+rawText_;
                bool found = false;
                for (;position < size_ && error_.empty();++position) {
                    size_t n = 0;
                    while (n < close.size() && at(position+n) >= 0 &&
                        std::tolower(at(position+n)) == static_cast<unsigned char>(close[n])) ++n;
                    if (n == close.size() && !nameChar(at(position+n))) { found = true; break; }
                }
                rawText_.clear(); if (!found) return false;
            }
            if (at(position) != '<') { ++position; continue; }
            const auto begin = position++;
            if (starts(position,"!--")) { position += 3; skip("-->"); continue; }
            if (starts(position,"![CDATA[")) { position += 8; skip("]]>"); continue; }
            if (at(position) == '?' || at(position) == '%') {
                const bool php = at(position) == '?'; ++position;
                if (!nonHtml_) { skip(php ? "?>" : "%>"); continue; }
                continue;
            }
            if (at(position) == '!') {
                char quote = 0; int brackets = 0;
                for (; position < size_ && error_.empty();++position) {
                    int c = at(position);
                    if (quote) { if (c == quote) quote = 0; }
                    else if (c == '\'' || c == '"') quote = char(c);
                    else if (c == '[') ++brackets;
                    else if (c == ']' && brackets) --brackets;
                    else if (c == '>' && !brackets) { ++position; break; }
                }
                continue;
            }
            tag = {}; tag.begin = begin;
            if (at(position) == '/') { tag.close = true; ++position; }
            if (!nameChar(at(position))) continue;
            while (nameChar(at(position))) {
                if (tag.name.size() >= budget_) { error_ = "标签名称超过资源预算。"; return false; }
                tag.name += char(at(position++));
            }
            tag.nameEnd = position;
            while (position < size_ && error_.empty()) {
                while (space(at(position))) ++position;
                const int c = at(position);
                if (c == '>') {
                    tag.end = ++position;
                    if (html_ && !nonHtml_ && !tag.close &&
                        (lower(tag.name) == "script" || lower(tag.name) == "style")) rawText_ = lower(tag.name);
                    return true;
                }
                if (c == '/' && at(position+1) == '>') { tag.self = true; position += 2; tag.end = position; return true; }
                if (c == '<' || c < 0) break;
                const auto attr = position;
                while (nameChar(at(position))) ++position;
                if (position == attr) { ++position; continue; }
                while (space(at(position))) ++position;
                if (at(position) == '=') {
                    ++position; while (space(at(position))) ++position;
                    int quote = at(position);
                    if (quote == '\'' || quote == '"') {
                        ++position; while (position < size_ && at(position) != quote && error_.empty()) ++position;
                        if (at(position) == quote) ++position;
                    } else while (position < size_ && !space(at(position)) && at(position) != '>' &&
                        !(at(position) == '/' && at(position+1) == '>') && error_.empty()) ++position;
                }
                if (tag.attributes.size() >= budget_/sizeof(DecorationRange)) {
                    error_ = "标签属性超过资源预算。"; return false;
                }
                tag.attributes.push_back({attr,position});
            }
        }
        return false;
    }
};
}

std::vector<DecorationRange> clickableUrls(const std::string &text,const std::string &custom) {
    std::vector<std::string> schemes;
    std::istringstream tokens("ftp:// http:// https:// mailto: file:// "+custom);
    for (std::string value;tokens >> value;) schemes.push_back(lower(value));
    std::vector<DecorationRange> ranges;
    // A single unwrapped line can span the entire document. Avoid making a
    // lower-case copy and comparing every scheme at every byte on each repaint.
    if (text.find(':') == std::string::npos && std::all_of(schemes.begin(),schemes.end(),
        [](const auto &value) { return value.find(':') != std::string::npos; })) return ranges;
    unsigned char folded[256];
    bool initial[256]{};
    for (int c = 0;c < 256;++c) folded[c] = static_cast<unsigned char>(c < 128 ? std::tolower(c) : c);
    for (const auto &value : schemes) initial[static_cast<unsigned char>(value.front())] = true;
    for (size_t i = 0;i < text.size();) {
        const auto first = folded[static_cast<unsigned char>(text[i])];
        if (!initial[first]) { ++i; continue; }
        size_t scheme = 0;
        for (const auto &value : schemes) {
            if (static_cast<unsigned char>(value.front()) != first || value.size() > text.size()-i) continue;
            if (std::equal(value.begin(),value.end(),text.begin()+i,
                [&](unsigned char expected,unsigned char actual) { return expected == folded[actual]; })) {
                scheme = value.size(); break;
            }
        }
        if (!scheme) { ++i; continue; }
        size_t end = i+scheme;
        for (;end < text.size();) {
            int32_t next = static_cast<int32_t>(end); UChar32 c; U8_NEXT(text.data(),next,int32_t(text.size()),c);
            if (c < 0 || u_isUWhiteSpace(c) || c == 0 || c == '"' || c == '<' || c == '>' ||
                c == '{' || c == '}' || c == 127) break;
            end = size_t(next);
        }
        while (end > i+scheme && (text[end-1] == '.' || text[end-1] == ',' || text[end-1] == ';' || text[end-1] == '!')) --end;
        if (end > i+scheme && i && (text[i-1] == '\'' || text[i-1] == '`') && text[end-1] == text[i-1]) --end;
        for (const auto pair : {std::pair<char,char>{'(',')'},{'[',']'}}) {
            if (end <= i+scheme || text[end-1] != pair.second) continue;
            auto excess = std::count(text.begin()+i,text.begin()+end,pair.second) -
                std::count(text.begin()+i,text.begin()+end,pair.first);
            while (excess > 0 && end > i+scheme && text[end-1] == pair.second) { --end; --excess; }
        }
        if (end > i+scheme) ranges.push_back({i,end});
        i = std::max(end,i+scheme);
    }
    return ranges;
}
std::string internetSearchUrl(const std::string &selection,const EditorSettings &s) {
    const char *engines[] = {"https://www.google.com/search?q=$(CURRENT_WORD)","https://duckduckgo.com/?q=$(CURRENT_WORD)",
        "https://www.google.com/search?q=$(CURRENT_WORD)","https://duckduckgo.com/?q=$(CURRENT_WORD)",
        "https://search.yahoo.com/search?q=$(CURRENT_WORD)","https://stackoverflow.com/search?q=$(CURRENT_WORD)"};
    auto url = s.searchEngine == 0 ? s.customSearch : std::string(engines[s.searchEngine]);
    url.erase(std::remove_if(url.begin(),url.end(),[](unsigned char c) { return std::isspace(c); }),url.end());
    if (url.rfind("http://",0) != 0 && url.rfind("https://",0) != 0) url = engines[0];
    const char *hex = "0123456789ABCDEF";
    std::string escaped;
    for (unsigned char c : selection) {
        if ((c < 128 && std::isalnum(c)) || c == '-' || c == '_' || c == '.' || c == '~') escaped += char(c);
        else { escaped += '%'; escaped += hex[c >> 4]; escaped += hex[c & 15]; }
    }
    const std::string token = "$(CURRENT_WORD)";
    for (size_t p = 0;(p = url.find(token,p)) != std::string::npos;p += escaped.size()) url.replace(p,token.size(),escaped);
    return url;
}
bool matchMarkup(const TextEncoding::ByteReader &read,uint64_t size,uint64_t caret,bool sensitive,bool nonHtml,
    MarkupDecoration &result,DiskDocument::Progress &progress,std::string &error,const ResourceLimits &limits) {
    error.clear(); MarkupDecoration output;
    Tag target;
    TagScanner locate(read,size,progress,error,ResourceLimits::mib(limits.selectionTextMiB),nonHtml,!sensitive);
    bool found = false;
    while (locate.next(target)) {
        if (target.begin > caret) break;
        if (caret < target.end) { found = true; break; }
    }
    if (!error.empty()) return false;
    if (!found) { result = {}; return true; }
    const auto key = [&](const Tag &tag) { return sensitive ? tag.name : lower(tag.name); };
    const auto addOpen = [&](const Tag &tag) {
        output.tags.push_back({tag.begin,tag.nameEnd});
        output.tags.push_back({tag.end-(tag.self ? 2u : 1u),tag.end});
        output.attributes = tag.attributes;
    };
    if (target.self) addOpen(target);
    else if (!target.close) {
        Tag candidate; uint64_t depth = 1;
        while (locate.next(candidate)) if (key(candidate) == key(target) && !candidate.self) {
            if (candidate.close) {
                if (--depth == 0) { addOpen(target); output.tags.push_back({candidate.begin,candidate.end}); break; }
            } else ++depth;
        }
    } else {
        TagScanner before(read,size,progress,error,ResourceLimits::mib(limits.selectionTextMiB),nonHtml,!sensitive);
        std::vector<Tag> stack; Tag candidate; uint64_t stackBytes = 0;
        while (before.next(candidate) && candidate.begin < target.begin) if (key(candidate) == key(target) && !candidate.self) {
            if (candidate.close) {
                if (!stack.empty()) {
                    stackBytes -= sizeof(Tag)+stack.back().name.size()+stack.back().attributes.size()*sizeof(DecorationRange);
                    stack.pop_back();
                }
            }
            else {
                stackBytes += sizeof(Tag)+candidate.name.size()+candidate.attributes.size()*sizeof(DecorationRange);
                if (stackBytes > ResourceLimits::mib(limits.selectionTextMiB)) {
                    error = "标签嵌套超过资源预算。"; return false;
                }
                stack.push_back(std::move(candidate));
            }
        }
        if (!stack.empty()) { addOpen(stack.back()); output.tags.push_back({target.begin,target.end}); }
    }
    if (!error.empty()) return false;
    result = std::move(output); return true;
}
std::string smartSelection(const DecorationSend &send,const EditorSettings &s,bool findWholeWord) {
    const auto a = send(SCI_GETSELECTIONSTART,0,0),b = send(SCI_GETSELECTIONEND,0,0);
    if (!s.smartHighlight || a == b || send(SCI_GETSELECTIONS,0,0) != 1 || send(SCI_SELECTIONISRECTANGLE,0,0)) return {};
    const bool whole = s.smartUseFind ? findWholeWord : s.smartWholeWord;
    if (whole && (send(SCI_WORDSTARTPOSITION,b,true) != a || send(SCI_WORDENDPOSITION,a,true) != b)) return {};
    if (send(SCI_LINEFROMPOSITION,a,0) != send(SCI_LINEFROMPOSITION,b,0)) return {};
    return rangeText(send,a,b);
}
void highlightVisibleWord(const DecorationSend &send,const std::string &word,bool sensitive,bool whole) {
    if (word.empty()) return;
    const auto range = visibleRange(send);
    const auto start = send(SCI_GETTARGETSTART,0,0),end = send(SCI_GETTARGETEND,0,0),flags = send(SCI_GETSEARCHFLAGS,0,0);
    send(SCI_SETSEARCHFLAGS,(sensitive ? SCFIND_MATCHCASE : 0)|(whole ? SCFIND_WHOLEWORD : 0),0);
    send(SCI_SETINDICATORCURRENT,SmartIndicator,0);
    for (auto p = range.first;p < range.second;) {
        send(SCI_SETTARGETRANGE,p,range.second);
        const auto hit = send(SCI_SEARCHINTARGET,word.size(),reinterpret_cast<intptr_t>(word.data()));
        if (hit < 0) break;
        const auto finish = send(SCI_GETTARGETEND,0,0);
        send(SCI_INDICATORFILLRANGE,hit,finish-hit); p = std::max(hit+1,finish);
    }
    send(SCI_SETTARGETRANGE,start,end); send(SCI_SETSEARCHFLAGS,flags,0);
}
void highlightVisibleUrls(const DecorationSend &send,const EditorSettings &s,bool clear) {
    if (clear) clearDecoration(send,UrlIndicator);
    if (!s.urlStyle) return;
    const auto range = visibleRange(send);
    const auto urls = clickableUrls(rangeText(send,range.first,range.second),s.uriSchemes);
    send(SCI_SETINDICATORCURRENT,UrlIndicator,0);
    for (auto url : urls) send(SCI_INDICATORFILLRANGE,range.first+url.begin,url.end-url.begin);
}
void renderMarkup(const DecorationSend &send,const MarkupDecoration &r,bool attributes,uint64_t origin) {
    for (const auto &entry : {std::pair<int,const std::vector<DecorationRange> *>{TagIndicator,&r.tags},
        {AttributeIndicator,&r.attributes}}) {
        clearDecoration(send,entry.first);
        if (entry.first == AttributeIndicator && !attributes) continue;
        const auto end = origin+uint64_t(send(SCI_GETLENGTH,0,0));
        for (auto range : *entry.second) {
            const auto a = std::max(origin,range.begin),b = std::min(end,range.end);
            if (a < b) send(SCI_INDICATORFILLRANGE,a-origin,b-a);
        }
    }
}
MarkupJob::MarkupJob(std::shared_ptr<const StreamArtifacts::PrintSnapshot> source,uint64_t caret,
    uint64_t first,uint64_t second,bool sensitive,bool nonHtml,ResourceLimits limits) {
    worker_ = std::thread([this,source,caret,first,second,sensitive,nonHtml,limits] {
        try {
            uint64_t position = 0;
            if (source->utf8Position(caret,position,progress,error) &&
                source->utf8Position(first,origins[0],progress,error) &&
                source->utf8Position(second,origins[1],progress,error))
                matchMarkup([source](uint64_t p,size_t n,std::string &text,std::string &error) {
                    return source->read(p,n,text,error);
                },source->size(),position,sensitive,nonHtml,result,progress,error,limits);
        } catch (const std::exception &e) { error = e.what(); }
        catch (...) { error = "全文标签匹配失败。"; }
        done_ = true;
    });
}
MarkupJob::~MarkupJob() {
    progress.cancel = true;
    if (worker_.joinable()) worker_.join();
}
