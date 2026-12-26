#pragma once
#include <algorithm>
#include <cstdint>
#include <limits>
#include <string>

// Format order follows ColumnEditorParam: decimal, hex, octal, binary, upper hex.
struct ColumnEditorSettings {
    std::string text;
    int32_t initial = -1, increase = -1, repeat = -1;
    int format = 0, leading = 0;
    bool numbers = true;
    std::string prefix;
};
struct ColumnRequest {
    std::string text;
    int64_t start = 1, step = 1;
    int width = 0;
    bool numbers = true, hexadecimal = false, cancelled = true;
    // Older macros keep their signed numbers, explicit width and selected-line range.
    bool original = false;
    uint64_t repeat = 1;
    int format = 0, leading = 0;
    std::string prefix;
};
inline unsigned columnBase(int format) {
    return format == 1 || format == 4 ? 16 : format == 2 ? 8 : format == 3 ? 2 : 10;
}
inline bool parseColumnNumber(const std::string &text,int format,int32_t &number) {
    if (text.empty()) { number = 0; return true; }
    try {
        size_t end = 0;
        const auto value = std::stoll(text,&end,columnBase(format));
        if (end != text.size() || value < INT32_MIN || value > INT32_MAX || value == -1) return false;
        number = static_cast<int32_t>(value); return true;
    } catch (...) { return false; }
}
inline std::string columnDigits(uint64_t value,int format) {
    const auto base = columnBase(format);
    const char *digits = format == 4 ? "0123456789ABCDEF" : "0123456789abcdef";
    std::string result;
    do { result.push_back(digits[value%base]); value /= base; } while (value);
    std::reverse(result.begin(),result.end()); return result;
}
inline bool validColumnRequest(const ColumnRequest &c) {
    if (c.prefix.size() > 1024 || c.prefix.find_first_of("\r\n\0",0,3) != std::string::npos) return false;
    if (c.width < 0 || c.width > 64 || c.text.find_first_of("\r\n\0",0,3) != std::string::npos) return false;
    return !c.original || (c.format >= 0 && c.format <= 4 && c.leading >= 0 && c.leading <= 2 &&
        c.repeat >= 1 && c.repeat <= INT32_MAX && c.start >= INT32_MIN && c.start <= INT32_MAX &&
        c.step >= INT32_MIN && c.step <= INT32_MAX && c.start != -1 && c.step != -1);
}
class ColumnSequence {
    ColumnRequest request_;
    size_t width_ = 0;
    bool value(uint64_t index,uint64_t &bits,std::string &error) const {
        const uint64_t groups = request_.original ? index/request_.repeat : index;
        if (!request_.original && request_.step) {
            const uint64_t increment = request_.step < 0 ?
                uint64_t(-(request_.step+1))+1 : uint64_t(request_.step);
            const uint64_t available = request_.step < 0 ?
                uint64_t(request_.start)-uint64_t(INT64_MIN) : uint64_t(INT64_MAX)-uint64_t(request_.start);
            if (groups > available/increment) { error = "编号超出 64 位整数范围，文档保留。"; return false; }
        }
        bits = uint64_t(request_.start)+groups*uint64_t(request_.step);
        return true;
    }
public:
    bool prepare(const ColumnRequest &request,uint64_t count,std::string &error) {
        request_ = request;
        if (!validColumnRequest(request)) { error = "列插入参数无效。"; return false; }
        uint64_t last;
        if (request.numbers && count && !value(count-1,last,error)) return false;
        width_ = request.original && request.numbers && count ?
            std::max(columnDigits(uint64_t(request.start),request.format).size(),
                columnDigits(last,request.format).size()) : size_t(request.width);
        return true;
    }
    bool text(uint64_t index,std::string &output,std::string &error) const {
        if (!request_.numbers) { output = request_.text; return true; }
        uint64_t bits;
        if (!value(index,bits,error)) return false;
        if (request_.original) {
            output = columnDigits(bits,request_.format);
            if (request_.leading && output.size() < width_)
                output.insert(0,width_-output.size(),request_.leading == 1 ? '0' : ' ');
        } else {
            const bool negative = bits > uint64_t(INT64_MAX);
            output = columnDigits(negative ? uint64_t(0)-bits : bits,request_.hexadecimal ? 4 : 0);
            if (output.size() < width_) output.insert(0,width_-output.size(),'0');
            if (negative) output.insert(output.begin(),'-');
        }
        output.insert(0,request_.prefix);
        return true;
    }
};

// The original ordinary column editor replaces each complete physical line.
// Keep that caret/anchor movement when emitting only the inserted bytes.
struct ColumnSelection {
    uint64_t anchor = 0, caret = 0, anchorVirtual = 0, caretVirtual = 0;
    void replaceLine(uint64_t begin,uint64_t removed,uint64_t inserted) {
        const auto erase = [&](uint64_t &position,uint64_t &virtualSpace) {
            if (position == begin) virtualSpace = 0;
            if (position > begin) {
                if (position > begin+removed) position -= removed;
                else { position = begin; virtualSpace = 0; }
            }
        };
        if (removed) { erase(anchor,anchorVirtual); erase(caret,caretVirtual); }
        const bool anchorFirst = anchor < caret,caretFirst = caret < anchor;
        const auto insert = [&](uint64_t &position,uint64_t &virtualSpace,bool first) {
            if (position > begin) position += inserted;
            else if (position == begin) {
                const auto consumed = std::min(inserted,virtualSpace);
                virtualSpace -= consumed; position += first ? inserted : consumed;
            }
        };
        if (inserted) {
            insert(anchor,anchorVirtual,anchorFirst); insert(caret,caretVirtual,caretFirst);
        }
    }
};
