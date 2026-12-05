#pragma once
#include "TextEncoding.h"
#include <algorithm>
#include <memory>
#include <utility>

// Sparse source-byte/Scintilla UTF-8 coordinates. The source remains external;
// neither the index nor a query retains document text.
class EncodedPositions {
    struct Point { uint64_t raw,text; };
    std::vector<Point> points_;
    uint64_t size_ = 0,start_ = 0,textSize_ = 0;
    std::string encoding_;
    bool direct_ = false;
    static uint64_t width(uint32_t cp) { return cp < 0x80 ? 1 : cp < 0x800 ? 2 : cp < 0x10000 ? 3 : 4; }
public:
    static std::shared_ptr<EncodedPositions> create(const TextEncoding::ByteReader &read,
        uint64_t size,uint64_t start,const std::string &encoding,bool binary,
        const std::function<bool()> &cancel,std::string &error) {
        auto result = std::make_shared<EncodedPositions>();
        result->size_ = size; result->start_ = binary ? 0 : start; result->encoding_ = encoding;
        result->direct_ = binary || TextEncoding::codecName(encoding) == "UTF-8";
        result->textSize_ = size-result->start_;
        if (result->direct_) return result;
        result->points_.push_back({start,0});
        result->textSize_ = 0;
        if (!TextEncoding::scan(read,size,start,encoding,[&](uint32_t cp,uint64_t begin,uint64_t) {
            if (begin-result->points_.back().raw >= 65536)
                result->points_.push_back({begin,result->textSize_});
            result->textSize_ += width(cp); return true;
        },cancel,error)) return {};
        result->points_.push_back({size,result->textSize_});
        return result;
    }
    uint64_t size() const { return textSize_; }
    bool map(const TextEncoding::ByteReader &read,uint64_t input,bool fromRaw,uint64_t &output,
        const std::function<bool()> &cancel,std::string &error,bool roundUp = false) const {
        if (input > (fromRaw ? size_ : textSize_)) { error = "修改轨迹坐标超出文档。"; return false; }
        if (cancel && cancel()) { error = "已取消修改轨迹定位。"; return false; }
        if (direct_) {
            output = fromRaw ? std::max(input,start_)-start_ : input+start_; return true;
        }
        auto it = std::upper_bound(points_.begin(),points_.end(),input,
            [fromRaw](uint64_t p,const Point &v) { return p < (fromRaw ? v.raw : v.text); });
        const auto point = it == points_.begin() ? points_.front() : *--it;
        uint64_t raw = point.raw,text = point.text;
        if (input > (fromRaw ? raw : text) && !TextEncoding::scan(read,size_,raw,encoding_,
            [&](uint32_t cp,uint64_t,uint64_t end) {
                const auto nextText = text+width(cp);
                if (input < (fromRaw ? end : nextText)) {
                    if (roundUp) { raw = end; text = nextText; }
                    return false;
                }
                raw = end; text = nextText;
                return input > (fromRaw ? raw : text);
            },cancel,error)) return false;
        output = fromRaw ? text : raw; return true;
    }
};
