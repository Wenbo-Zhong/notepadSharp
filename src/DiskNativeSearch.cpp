#include "DiskNativeSearch.h"
#include "App.h"
#include "Scintilla.h"
#include "SearchWord.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <fstream>
#include <filesystem>
#include <iterator>
#include <locale>
#include <regex>
#include <stdexcept>
#include "Position.h"
#include "CharClassify.h"
#include "RESearch.h"

namespace {
using Position = Sci::Position;
class Reader final : public Scintilla::Internal::CharacterIndexer {
    const StreamArtifacts::PrintSnapshot &snapshot_;
    mutable std::string cache_;
    mutable uint64_t begin_ = 0;
    mutable unsigned ticks_ = 0;
    mutable bool boundaryReadFailed_ = false;
    DiskDocument::Progress &progress_;
    std::chrono::steady_clock::time_point deadline_{};
public:
    uint64_t size;
    uint64_t regexEnd = UINT64_MAX;
    Reader(const StreamArtifacts::PrintSnapshot &snapshot,DiskDocument::Progress &progress):
        snapshot_(snapshot),progress_(progress),size(snapshot.size()) {
        if (size > static_cast<uint64_t>(INTPTR_MAX)) throw std::runtime_error("无法打开全文 UTF-8 搜索快照。");
    }
    void regexDeadline() { deadline_ = std::chrono::steady_clock::now()+std::chrono::seconds(2); }
    void clearDeadline() { deadline_ = {}; }
    void check() const {
        if (boundaryReadFailed_) throw std::runtime_error("全文搜索字符边界读取失败。");
        if (progress_.cancel) throw std::runtime_error("全文原生搜索已取消。");
    }
    char at(uint64_t p) const {
        if (!(++ticks_%4096)) {
            if (progress_.cancel) throw std::runtime_error("全文原生搜索已取消。");
            if (deadline_ != std::chrono::steady_clock::time_point{} && std::chrono::steady_clock::now() > deadline_)
                throw std::runtime_error("原生正则单次匹配超过 2 秒预算。");
        }
        if (p >= size) return 0;
        if (p < begin_ || p >= begin_+cache_.size()) {
            begin_ = p/(DiskDocument::PageBytes/2)*(DiskDocument::PageBytes/2);
            std::string error;
            const auto n = static_cast<size_t>(std::min<uint64_t>(DiskDocument::PageBytes,size-begin_));
            if (!snapshot_.read(begin_,n,cache_,error)) throw std::runtime_error(error);
            progress_.bytes = p;
        }
        return cache_[static_cast<size_t>(p-begin_)];
    }
    unsigned width(uint64_t p) const {
        const auto c = static_cast<unsigned char>(at(p));
        return c < 0x80 ? 1 : c < 0xe0 ? 2 : c < 0xf0 ? 3 : 4;
    }
    uint32_t scalar(uint64_t p) const {
        if (p >= size) return 0;
        const auto n = width(p);
        uint32_t cp = static_cast<unsigned char>(at(p)) & (n == 1 ? 0x7f : n == 2 ? 0x1f : n == 3 ? 0x0f : 7);
        for (unsigned i = 1;i < n;++i) cp = (cp<<6)|(static_cast<unsigned char>(at(p+i))&63);
        return cp;
    }
    uint64_t next(uint64_t p) const { return std::min(size,p+width(p)); }
    uint64_t previous(uint64_t p) const {
        if (!p) return 0;
        --p; while (p && (static_cast<unsigned char>(at(p))&0xc0) == 0x80) --p;
        return p;
    }
    uint64_t lineStart(uint64_t p) const {
        if (p < size && p && at(p) == '\n' && at(p-1) == '\r') --p;
        while (p && at(p-1) != '\n' && at(p-1) != '\r') --p;
        return p;
    }
    uint64_t lineEnd(uint64_t p) const {
        while (p < size && at(p) != '\r' && at(p) != '\n') ++p;
        return p;
    }
    uint64_t afterLine(uint64_t p) const {
        if (p < size) {
            const auto c = at(p++);
            if (c == '\r' && p < size && at(p) == '\n') ++p;
        }
        return p;
    }
    char CharAt(Position p) const override {
        return p < 0 || static_cast<uint64_t>(p) >= regexEnd ? 0 : at(static_cast<uint64_t>(p));
    }
    Position MovePositionOutsideChar(Position p,Position direction) const noexcept override {
        try {
            p = std::clamp<Position>(p,0,static_cast<Position>(size));
            while (p > 0 && static_cast<uint64_t>(p) < size && (static_cast<unsigned char>(at(p))&0xc0) == 0x80)
                p += direction < 0 ? -1 : 1;
            return p;
        } catch (...) { boundaryReadFailed_ = true; return p; }
    }
};
struct WideIterator {
    using iterator_category = std::bidirectional_iterator_tag;
    using value_type = wchar_t;
    using difference_type = intptr_t;
    using pointer = const wchar_t *;
    using reference = wchar_t;
    const Reader *reader = nullptr;
    uint64_t position = 0;
    bool second = false;
    WideIterator() = default;
    WideIterator(const Reader *r,uint64_t p):reader(r),position(p) {}
    wchar_t operator*() const {
        const auto cp = reader->scalar(position);
        if (sizeof(wchar_t) == 2 && cp >= 0x10000)
            return static_cast<wchar_t>(second ? 0xdc00+((cp-0x10000)&1023) : 0xd800+((cp-0x10000)>>10));
        return static_cast<wchar_t>(cp);
    }
    WideIterator &operator++() {
        if (sizeof(wchar_t) == 2 && !second && reader->scalar(position) >= 0x10000) second = true;
        else { position = reader->next(position); second = false; }
        return *this;
    }
    WideIterator operator++(int) { auto old = *this; ++*this; return old; }
    WideIterator &operator--() {
        if (second) second = false;
        else { position = reader->previous(position); second = sizeof(wchar_t) == 2 && reader->scalar(position) >= 0x10000; }
        return *this;
    }
    WideIterator operator--(int) { auto old = *this; --*this; return old; }
    bool operator==(const WideIterator &b) const { return reader == b.reader && position == b.position && second == b.second; }
    bool operator!=(const WideIterator &b) const { return !(*this == b); }
    uint64_t roundUp() const { return second ? reader->next(position) : position; }
};
}
bool searchDiskNative(const DiskDocument &document,const StreamArtifacts::PrintSnapshot &snapshot,
    const std::string &input,unsigned flags,uint64_t anchor,bool backwards,
    DiskNativeSearchResult &result,DiskDocument::Progress &progress,std::string &error) {
    error.clear();
    try {
        if (progress.cancel) throw std::runtime_error("全文原生搜索已取消。");
        anchor = std::clamp(anchor,document.contentStart(),document.size());
        const auto pattern = input.substr(0,input.find('\0'));
        uint64_t start = 0;
        if (!snapshot.utf8Position(std::min(anchor,document.size()),start,progress,error)) return false;
        DiskNativeSearchResult planned;
        Reader text(snapshot,progress);
        if (!(flags&SCFIND_REGEXP) || pattern.empty()) {
            FindRequest query; query.cancelled = false; query.find = pattern;
            query.matchCase = flags&SCFIND_MATCHCASE; query.wholeWord = flags&SCFIND_WHOLEWORD;
            if (pattern.empty()) { planned.found = true; planned.match = {anchor,anchor}; }
            else if (!document.scanSearch(query,false,[&](const DiskDocument::Match &match,const std::string &) {
                if (backwards && match.end > anchor) return match.begin <= anchor;
                if (flags&SCFIND_WORDSTART) {
                    uint64_t p = 0;
                    if (!snapshot.utf8Position(match.begin,p,progress,error)) throw std::runtime_error(error);
                    const auto type = searchWordClass(text.scalar(p));
                    if (!type || (p && searchWordClass(text.scalar(text.previous(p))) == type)) return true;
                }
                planned.found = true; planned.match = match; return backwards;
            },progress,error,1024*1024,backwards ? 0 : anchor,backwards)) return false;
        } else {
            // Native regex ranges move a CRLF interior to the next line; literal search
            // keeps its original byte anchor.
            if (start && start < text.size && text.at(start) == '\n' && text.at(start-1) == '\r') ++start;
            Scintilla::Internal::CharClassify characters;
            Scintilla::Internal::RESearch expression(&characters);
            std::wregex wide;
            if (flags&SCFIND_CXX11REGEX) {
                std::wstring decoded;
                if (!TextEncoding::scan([&](uint64_t p,size_t n,std::string &out,std::string &) {
                        out = pattern.substr(static_cast<size_t>(p),n); return true;
                    },pattern.size(),0,"UTF-8",[&](uint32_t cp,uint64_t,uint64_t) {
                        if (sizeof(wchar_t) == 2 && cp >= 0x10000) {
                            decoded += static_cast<wchar_t>(0xd800+((cp-0x10000)>>10));
                            decoded += static_cast<wchar_t>(0xdc00+((cp-0x10000)&1023));
                        } else decoded += static_cast<wchar_t>(cp);
                        return true;
                    },[&] { return progress.cancel.load(); },error)) return false;
                wide.assign(decoded,std::regex::ECMAScript|((flags&SCFIND_MATCHCASE) ? std::regex::flag_type{} : std::regex::icase));
            } else if (const auto failure = expression.Compile(pattern.data(),pattern.size(),flags&SCFIND_MATCHCASE,flags&SCFIND_POSIX))
                throw std::runtime_error(std::string("原生正则无效：")+failure);
            auto line = text.lineStart(start);
            for (;;) {
                text.clearDeadline();
                const auto physicalEnd = text.lineEnd(line);
                const auto begin = backwards ? line : std::max(line,start);
                const auto end = backwards ? std::min(physicalEnd,start) : physicalEnd;
                text.regexEnd = end;
                uint64_t foundBegin = 0,foundEnd = 0; bool found = false;
                text.regexDeadline();
                if (flags&SCFIND_CXX11REGEX) {
                    auto matchFlags = [&](uint64_t at) {
                        auto value = std::regex_constants::match_default;
                        if (at != line) value |= std::regex_constants::match_not_bol;
                        if (end != physicalEnd) value |= std::regex_constants::match_not_eol;
                        return value;
                    };
                    for (std::regex_iterator<WideIterator> it(WideIterator(&text,begin),WideIterator(&text,end),wide,matchFlags(begin)),
                            last;it != last;++it) {
                        const auto &match = *it;
                        found = true; foundBegin = match[0].first.position; foundEnd = match[0].second.roundUp();
                        if (!backwards) break;
                    }
                } else if (!(begin != line && pattern.front() == '^') &&
                    !(end != physicalEnd && pattern.back() == '$' && (pattern.size() < 2 || pattern[pattern.size()-2] != '\\'))) {
                    expression.SetLineRange(begin,end);
                    if (expression.Execute(text,begin,end)) {
                        found = true; foundBegin = expression.bopat[0];
                        foundEnd = text.MovePositionOutsideChar(expression.eopat[0],1);
                        if (backwards && pattern.front() != '^')
                            while (foundEnd < end) {
                                const auto next = foundBegin == foundEnd ? text.next(foundEnd) : foundEnd;
                                if (!expression.Execute(text,next,end)) break;
                                foundBegin = expression.bopat[0];
                                foundEnd = text.MovePositionOutsideChar(expression.eopat[0],1);
                            }
                    }
                }
                text.check();
                if (found) {
                    if (!snapshot.sourcePosition(foundBegin,planned.match.begin,progress,error) ||
                        !snapshot.sourcePosition(foundEnd,planned.match.end,progress,error)) return false;
                    planned.found = true; break;
                }
                if (backwards) { if (!line) break; line = text.lineStart(line-1); }
                else { if (physicalEnd == text.size) break; line = text.afterLine(physicalEnd); }
            }
        }
        text.check();
        result = planned; return true;
    } catch (const std::exception &e) { error = e.what(); return false; }
}
