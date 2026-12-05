#include "DiskNativeBuffer.h"
#include <stdexcept>

std::shared_ptr<DiskNativeBuffer::Data> DiskNativeBuffer::decode(
    std::string bytes,uint64_t source,bool original,std::string &error) const {
    auto data = std::make_shared<Data>();
    data->bytes = std::move(bytes); data->source = source; data->original = original;
    if (encoding_ == "UTF-8") { data->text = data->bytes; return data; }
    size_t consumed = 0;
    if (!TextEncoding::decodeAvailable(data->bytes,encoding_,data->text,consumed,error) ||
        consumed != data->bytes.size()) return {};
    data->checkpoints.emplace_back(0,0);
    size_t utf8 = 0;
    if (!TextEncoding::scan([&](uint64_t p,size_t n,std::string &out,std::string &) {
            out = data->bytes.substr(static_cast<size_t>(p),n); return true;
        },data->bytes.size(),0,encoding_,[&](uint32_t cp,uint64_t,uint64_t end) {
            utf8 += cp <= 0x7f ? 1 : cp <= 0x7ff ? 2 : cp <= 0xffff ? 3 : 4;
            if (utf8-data->checkpoints.back().first >= 4096)
                data->checkpoints.emplace_back(utf8,static_cast<size_t>(end));
            return true;
        },{},error)) return {};
    return data;
}
size_t DiskNativeBuffer::byte(const Data &data,size_t utf8) const {
    if (encoding_ == "UTF-8") return std::min(utf8,data.bytes.size());
    if (utf8 == data.text.size()) return data.bytes.size();
    const auto at = std::upper_bound(data.checkpoints.begin(),data.checkpoints.end(),utf8,
        [](size_t p,const auto &point) { return p < point.first; });
    const auto checkpoint = *std::prev(at);
    size_t offset = 0; std::string error;
    const auto count = std::min<size_t>(16388,data.bytes.size()-checkpoint.second);
    if (!TextEncoding::originalPosition(data.bytes.substr(checkpoint.second,count),encoding_,
            utf8-checkpoint.first,offset,error)) throw std::runtime_error(error);
    return checkpoint.second+offset;
}
uint64_t DiskNativeBuffer::bytes(const Piece &piece) const {
    return piece.data ? byte(*piece.data,piece.end)-byte(*piece.data,piece.begin) : piece.gap;
}
bool DiskNativeBuffer::prepare(const DiskDocument &source,const DiskSelections &selection,const ResourceLimits &limits,
    DiskDocument::Progress &progress,std::string &error,uint64_t followingLines) {
    error.clear();
    if (selection.empty() || selection.main >= selection.ranges.size() ||
        selection.ranges.size() > static_cast<size_t>(limits.selectionCount)) {
        error = "全文原生编辑选区无效或超过数量限额。"; return false;
    }
    encoding_ = source.encoding() == "UTF-8 BOM" ? "UTF-8" : source.encoding();
    version_ = source.version(); budget_ = ResourceLimits::mib(limits.selectionTextMiB); originalSize_ = source.size();
    text_.clear(); pieces_.clear(); inserted_ = 0; insertedBytes_ = 0; changed_ = false;
    rawEnds_.clear(); visibleEnds_.clear();
    std::vector<DiskDocument::Match> ranges;
    auto ordered = selection.ranges;
    std::sort(ordered.begin(),ordered.end(),[](const auto &a,const auto &b) { return a.begin() < b.begin(); });
    for (const auto &selection : ordered) {
        if (progress.cancel) { error = "全文原生编辑已取消。"; return false; }
        if (selection.begin() < source.contentStart() || selection.end() > source.size()) {
            error = "全文原生编辑选区超出文档。"; return false;
        }
        if (!ranges.empty() && selection.begin() >= ranges.back().begin && selection.end() <= ranges.back().end) continue;
        DiskDocument::Location first,last,begin,end;
        if (!source.location(selection.begin(),first,progress,error) ||
            !source.location(selection.end(),last,progress,error) ||
            !source.linePosition(first.line > 2 ? first.line-2 : 1,1,begin,progress,error)) return false;
        if (source.lineCount()-last.line > followingLines) {
            if (!source.linePosition(last.line+followingLines+1,1,end,progress,error)) return false;
        } else end.byte = source.size();
        if (!ranges.empty() && begin.byte <= ranges.back().end) ranges.back().end = std::max(ranges.back().end,end.byte);
        else ranges.push_back({begin.byte,end.byte});
    }
    uint64_t total = 0,from = 0;
    for (const auto &range : ranges) {
        if (range.end-range.begin > budget_-total) {
            error = "全文原生编辑上下文超过多选文本资源限额，文档保留。"; return false;
        }
        total += range.end-range.begin;
        if (range.begin > from) pieces_.push_back({{},0,0,range.begin-from,from});
        std::string raw;
        for (auto p = range.begin;p < range.end;) {
            if (progress.cancel) { error = "全文原生编辑已取消。"; return false; }
            std::string part;
            if (!source.read(p,static_cast<size_t>(std::min<uint64_t>(DiskDocument::PageBytes,range.end-p)),part,error)) return false;
            raw += part; p += part.size();
        }
        auto data = decode(std::move(raw),range.begin,true,error);
        if (!data) return false;
        if (data->text.size() > budget_-text_.size()) {
            error = "全文原生编辑解码超过多选文本资源限额，文档保留。"; return false;
        }
        text_ += data->text; pieces_.push_back({data,0,data->text.size(),0}); from = range.end;
    }
    if (from < source.size()) pieces_.push_back({{},0,0,source.size()-from,from});
    return true;
}
std::vector<DiskNativeBuffer::Span> DiskNativeBuffer::originalSpans() const {
    std::vector<Span> spans;
    for (const auto &piece : pieces_) if (piece.data && piece.data->original)
        spans.push_back({piece.data->source,piece.length()});
    return spans;
}
intptr_t DiskNativeBuffer::local(uint64_t original) const {
    size_t position = 0;
    for (const auto &piece : pieces_) {
        if (piece.data) {
            const auto &data = *piece.data;
            if (data.original && original >= data.source && original <= data.source+data.bytes.size()) {
                if (encoding_ == "UTF-8") return static_cast<intptr_t>(position+original-data.source);
                const auto at = std::upper_bound(data.checkpoints.begin(),data.checkpoints.end(),original-data.source,
                    [](uint64_t p,const auto &point) { return p < point.second; });
                const auto checkpoint = *std::prev(at);
                std::string decoded,error; size_t consumed = 0;
                if (!TextEncoding::decodeAvailable(data.bytes.substr(checkpoint.second,original-data.source-checkpoint.second),
                        encoding_,decoded,consumed,error))
                    throw std::runtime_error(error);
                return static_cast<intptr_t>(position+checkpoint.first+decoded.size());
            }
        }
        position += piece.length();
    }
    throw std::runtime_error("原生编辑上下文未覆盖选区。");
}
uint64_t DiskNativeBuffer::raw(intptr_t position) const {
    if (position < 0) throw std::runtime_error("原生编辑返回无效位置。");
    if (rawEnds_.empty()) {
        uint64_t raw = 0; size_t visible = 0;
        for (const auto &piece : pieces_) {
            raw += bytes(piece); visible += piece.length();
            rawEnds_.push_back(raw); visibleEnds_.push_back(visible);
        }
    }
    const auto at = std::upper_bound(visibleEnds_.begin(),visibleEnds_.end(),static_cast<size_t>(position));
    if (at == visibleEnds_.end()) {
        if (!visibleEnds_.empty() && static_cast<size_t>(position) != visibleEnds_.back())
            throw std::runtime_error("原生编辑返回的位置超出上下文。");
        for (size_t i = pieces_.size();i > 0;--i) if (pieces_[i-1].data) return rawEnds_[i-1];
        return rawEnds_.empty() ? 0 : rawEnds_.back();
    }
    const auto index = static_cast<size_t>(at-visibleEnds_.begin());
    const auto &piece = pieces_[index];
    const auto before = index ? visibleEnds_[index-1] : 0;
    return (index ? rawEnds_[index-1] : 0)+
        byte(*piece.data,piece.begin+position-before)-byte(*piece.data,piece.begin);
}
bool DiskNativeBuffer::split(size_t position,size_t &index,std::string &error) {
    size_t at = 0;
    for (size_t i = 0;i < pieces_.size();++i) {
        auto &piece = pieces_[i];
        if (!piece.data) continue;
        if (position < at+piece.length()) {
            const auto within = position-at;
            if (within) {
                auto right = piece; right.begin += within; piece.end = right.begin;
                pieces_.insert(pieces_.begin()+i+1,std::move(right)); index = i+1;
            } else index = i;
            return true;
        }
        at += piece.length();
        if (position == at) {
            size_t next = i+1;
            while (next < pieces_.size() && !pieces_[next].data) ++next;
            if (next == pieces_.size()) { index = i+1; return true; }
        }
    }
    if (!position && text_.empty()) { index = pieces_.size(); return true; }
    error = "原生编辑位置超出上下文。"; return false;
}
bool DiskNativeBuffer::insert(intptr_t position,const std::string &text,std::string &error) {
    if (position < 0 || text.size() > budget_-std::min(budget_,inserted_)) {
        error = "全文原生编辑输出超过多选文本资源限额，文档保留。"; return false;
    }
    std::string encoded;
    if (!encodeDiskFragment(text,encoding_,encoded,error)) return false;
    if (encoded.size() > budget_-std::min(budget_,insertedBytes_)) {
        error = "全文原生编辑编码输出超过多选文本资源限额，文档保留。"; return false;
    }
    const auto encodedSize = encoded.size();
    auto data = decode(std::move(encoded),0,false,error);
    if (!data || data->text != text) { if (error.empty()) error = "原生编辑输出无法按原编码无损保存。"; return false; }
    size_t index = 0;
    if (!split(static_cast<size_t>(position),index,error)) return false;
    pieces_.insert(pieces_.begin()+index,{data,0,text.size(),0});
    rawEnds_.clear(); visibleEnds_.clear();
    inserted_ += text.size(); insertedBytes_ += encodedSize; changed_ = true; return true;
}
bool DiskNativeBuffer::erase(intptr_t position,intptr_t length,std::string &error) {
    if (position < 0 || length < 0) { error = "原生删除范围无效。"; return false; }
    if (!length) return true;
    rawEnds_.clear(); visibleEnds_.clear();
    size_t first = 0,last = 0;
    if (!split(static_cast<size_t>(position+length),last,error) || !split(static_cast<size_t>(position),first,error) ||
        !split(static_cast<size_t>(position+length),last,error)) return false;
    for (size_t i = first;i < last;++i) if (!pieces_[i].data) {
        error = "原生编辑超出已加载上下文，文档保留。"; return false;
    }
    pieces_.erase(pieces_.begin()+first,pieces_.begin()+last); changed_ = true; return true;
}
bool DiskNativeBuffer::apply(DiskDocument &target,DiskDocument::Progress &progress,std::string &error) const {
    if (target.version() != version_) { error = "文档已变化，请重试全文原生编辑。"; return false; }
    return rewrite(target,progress,error);
}
std::unique_ptr<DiskDocument::Adoption> DiskNativeBuffer::prepareAdoption(const DiskDocument &target,
    DiskDocument::Progress &progress,std::string &error) const {
    if (target.version() != version_) { error = "文档已变化，未准备替换。"; return {}; }
    auto output = target.snapshot(error);
    if (!output) return {};
    struct Cleanup { DiskDocument *document; ~Cleanup() { document->discard(); } } cleanup{output.get()};
    if (!rewrite(*output,progress,error)) return {};
    return target.prepareAdoption(*output,progress,error);
}
bool DiskNativeBuffer::rewrite(DiskDocument &target,DiskDocument::Progress &progress,std::string &error) const {
    if (!changed_) return true;
    std::vector<DiskChangeHistory::Edit> changes;
    const auto ranges = edits();
    // Descending source ranges keep offsets stable and retain untouched gaps.
    for (auto it = ranges.rbegin();it != ranges.rend();++it)
        changes.push_back({it->range.begin,it->range.end-it->range.begin,it->length});
    return target.rewrite([&](const FileByteSink &sink,std::string &failure) {
        for (const auto &piece : pieces_) {
            if (progress.cancel) { failure = "全文原生编辑已取消，文档保留。"; return false; }
            if (!piece.data) {
                for (uint64_t p = piece.gapBegin;p < piece.gapBegin+piece.gap;) {
                    std::string part;
                    if (!target.read(p,static_cast<size_t>(std::min<uint64_t>(DiskDocument::PageBytes,piece.gapBegin+piece.gap-p)),part,failure) ||
                        !sink(part.data(),part.size())) return false;
                    p += part.size();
                }
            } else {
                const auto &data = *piece.data;
                const auto begin = byte(data,piece.begin),end = byte(data,piece.end);
                for (size_t p = begin;p < end;) {
                    if (progress.cancel) { failure = "全文原生编辑已取消。"; return false; }
                    const auto n = std::min(DiskDocument::PageBytes,end-p);
                    if (!sink(data.bytes.data()+p,n)) return false;
                    p += n;
                }
            }
        }
        return true;
    },progress,error,{},&changes);
}
std::vector<DiskEditSpan> DiskNativeBuffer::edits() const {
    std::vector<DiskEditSpan> result;
    uint64_t from = 0,inserted = 0;
    for (const auto &piece : pieces_) {
        if (piece.data && !piece.data->original) { inserted += bytes(piece); continue; }
        const auto begin = piece.data ? piece.data->source+byte(*piece.data,piece.begin) : piece.gapBegin;
        if (begin > from || inserted) result.push_back({{from,begin},inserted});
        from = begin+bytes(piece); inserted = 0;
    }
    if (from < originalSize_ || inserted) result.push_back({{from,originalSize_},inserted});
    return result;
}
