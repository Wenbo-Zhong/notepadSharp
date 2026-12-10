#pragma once
#include <cstdint>
#include <functional>
#include <stdexcept>
#include <string>
#include <utility>

// A bounded UTF-8 byte window, in Scintilla coordinates. Delimiter preferences
// are bytes in the original editor, including values above ASCII.
class DelimiterTextCursor {
public:
    struct Byte { uint32_t cp; uint64_t begin,end; };
    using Load = std::function<void(uint64_t,uint64_t &,std::string &)>;
private:
    uint64_t length_,begin_ = 0;
    Load load_;
    std::function<bool()> ready_;
    std::string bytes_;
    unsigned ticks_ = 0;
    void check() {
        if (!ready_()) throw std::runtime_error("分隔符选择已取消或文档已变化。");
    }
public:
    DelimiterTextCursor(uint64_t length,Load load,std::function<bool()> ready)
        : length_(length),load_(std::move(load)),ready_(std::move(ready)) {}
    uint64_t first() const { return 0; }
    uint64_t end() const { return length_; }
    Byte at(uint64_t p) {
        if (!(++ticks_%1024)) check();
        if (p >= length_) return {0,length_,length_};
        if (p < begin_ || p-begin_ >= bytes_.size()) {
            check(); load_(p,begin_,bytes_); check();
        }
        if (p < begin_ || p-begin_ >= bytes_.size())
            throw std::runtime_error("无法定位编辑器字节。");
        return {static_cast<unsigned char>(bytes_[static_cast<size_t>(p-begin_)]),p,p+1};
    }
    Byte before(uint64_t p) { return p ? at(p-1) : Byte{0,0,0}; }
    uint64_t lineStart(uint64_t p) {
        if (p < end() && at(p).cp == '\n' && p && before(p).cp == '\r') --p;
        while (p) {
            const auto s = before(p);
            if (s.cp == '\r' || s.cp == '\n') break;
            p = s.begin;
        }
        return p;
    }
    uint64_t afterLine(uint64_t p) {
        if (p < end() && at(p).cp == '\n' && p && before(p).cp == '\r') --p;
        while (p < end()) {
            const auto s = at(p); p = s.end;
            if (s.cp == '\n') break;
            if (s.cp == '\r') {
                if (p < end() && at(p).cp == '\n') ++p;
                break;
            }
        }
        return p;
    }
};
