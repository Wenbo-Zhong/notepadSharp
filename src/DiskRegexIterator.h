#pragma once
#include "DiskDocument.h"
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>

// Boost sees UTF-16 units represented as wchar_t, identically to the normal editor.
// Copies of an iterator share a small cache, never the full input text.
class DiskRegexInput {
    struct Block {
        int64_t begin = -1;
        size_t count = 0;
        uint64_t used = 0;
        std::array<unsigned char,65536> bytes{};
    };
    std::ifstream stream_;
    std::array<Block,4> blocks_;
    uint64_t clock_ = 0, checks_ = 0;
    DiskDocument::Progress &progress_;
    std::chrono::steady_clock::time_point deadline_;
    int timeLimit_;
public:
    int64_t length;
    DiskRegexInput(const std::string &path,int64_t size,DiskDocument::Progress &progress,int timeLimit = 2000)
        : stream_(std::filesystem::u8path(path),std::ios::binary),progress_(progress),timeLimit_(timeLimit),length(size) {
        if (!stream_) throw std::runtime_error("无法打开正则搜索快照。");
        resetDeadline();
    }
    void resetDeadline() { deadline_ = std::chrono::steady_clock::now()+std::chrono::milliseconds(timeLimit_); checks_ = 0; }
    wchar_t at(int64_t position) {
        if (!(checks_++ & 4095)) {
            if (progress_.cancel) throw std::runtime_error("已取消目录搜索。");
            if (std::chrono::steady_clock::now() > deadline_)
                throw std::runtime_error("正则匹配超过 "+std::to_string(timeLimit_)+" 毫秒。");
        }
        if (position < 0 || position >= length) throw std::out_of_range("正则读取位置越界。");
        const auto begin = position/32768*32768;
        auto *block = &blocks_[0];
        for (auto &candidate : blocks_) {
            if (candidate.begin == begin) { block = &candidate; break; }
            if (candidate.used < block->used) block = &candidate;
        }
        if (block->begin != begin) {
            block->count = static_cast<size_t>(std::min<int64_t>(32768,length-begin));
            stream_.clear(); stream_.seekg(begin*2);
            stream_.read(reinterpret_cast<char *>(block->bytes.data()),block->count*2);
            if (static_cast<size_t>(stream_.gcount()) != block->count*2)
                throw std::runtime_error("正则搜索快照读取失败。");
            block->begin = begin;
        }
        block->used = ++clock_;
        const auto offset = static_cast<size_t>(position-begin)*2;
        return static_cast<wchar_t>(block->bytes[offset]|(block->bytes[offset+1]<<8));
    }
};
template<class Input>
struct RegexInputIterator {
    using iterator_category = std::random_access_iterator_tag;
    using value_type = wchar_t;
    using difference_type = int64_t;
    using pointer = void;
    using reference = wchar_t;
    Input *input = nullptr;
    int64_t position = 0;
    reference operator*() const { return input->at(position); }
    reference operator[](difference_type n) const { return input->at(position+n); }
    RegexInputIterator &operator++() { ++position; return *this; }
    RegexInputIterator operator++(int) { auto copy = *this; ++*this; return copy; }
    RegexInputIterator &operator--() { --position; return *this; }
    RegexInputIterator operator--(int) { auto copy = *this; --*this; return copy; }
    RegexInputIterator &operator+=(difference_type n) { position += n; return *this; }
    RegexInputIterator &operator-=(difference_type n) { position -= n; return *this; }
    friend RegexInputIterator operator+(RegexInputIterator a,difference_type n) { return a += n; }
    friend RegexInputIterator operator+(difference_type n,RegexInputIterator a) { return a += n; }
    friend RegexInputIterator operator-(RegexInputIterator a,difference_type n) { return a -= n; }
    friend difference_type operator-(RegexInputIterator a,RegexInputIterator b) { return a.position-b.position; }
    friend bool operator==(RegexInputIterator a,RegexInputIterator b) { return a.position == b.position; }
    friend bool operator!=(RegexInputIterator a,RegexInputIterator b) { return !(a == b); }
    friend bool operator<(RegexInputIterator a,RegexInputIterator b) { return a.position < b.position; }
    friend bool operator>(RegexInputIterator a,RegexInputIterator b) { return b < a; }
    friend bool operator<=(RegexInputIterator a,RegexInputIterator b) { return !(b < a); }
    friend bool operator>=(RegexInputIterator a,RegexInputIterator b) { return !(a < b); }
};
using DiskRegexIterator = RegexInputIterator<DiskRegexInput>;
struct BoundedRegexOutput {
    using iterator_category = std::output_iterator_tag;
    std::wstring *text;
    size_t limit;
    BoundedRegexOutput &operator*() { return *this; }
    BoundedRegexOutput &operator++() { return *this; }
    BoundedRegexOutput operator++(int) { return *this; }
    BoundedRegexOutput &operator=(wchar_t c) {
        if (text->size() >= limit) throw std::runtime_error("单条替换展开超过预览预算。");
        *text += c; return *this;
    }
};
