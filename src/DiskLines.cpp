#include "DiskDocument.h"
#include "EncodedPositions.h"
#include "LineEnding.h"
#include "picosha2.h"
#include <algorithm>

namespace {
using Location = DiskDocument::Location;
void before(Location &at,bool &cr,uint32_t cp,uint64_t begin) {
    if (cr && cp != '\n') { ++at.line; at.column = 1; cr = false; }
    at.byte = begin;
}
void after(Location &at,bool &cr,uint32_t cp,uint64_t end) {
    at.byte = end;
    if (cp == '\r') cr = true;
    else if (cp == '\n') { ++at.line; at.column = 1; cr = false; }
    else ++at.column;
}
}
bool DiskDocument::buildLineIndex(Progress &progress,std::string &error,bool editorUtf8) const {
    if (linesReady_) return true;
    lineStarts_.clear();
    std::vector<LinePoint> points = linesAppend_ ? lines_ : std::vector<LinePoint>{};
    Location at = linesAppend_ ? lineEnd_.at : Location{std::min(bom_,size_),1,1};
    bool cr = linesAppend_ && lineEnd_.cr;
    FirstLineEnding firstEol(linesAppend_ ? firstLineEnding_ : -1);
    if (points.empty()) points.push_back({at,cr});
    uint64_t stride = linesAppend_ ? lineStride_ : 1024*1024, next = points.back().at.byte+stride;
    const bool ok = TextEncoding::scan([this](uint64_t p,size_t n,std::string &b,std::string &e) { return read(p,n,b,e); },
        size_,at.byte,encoding_,[&](uint32_t cp,uint64_t begin,uint64_t end) {
            firstEol.scalar(cp);
            before(at,cr,cp,begin); after(at,cr,cp,end);
            if (end >= next) {
                points.push_back({at,cr}); progress.bytes = end;
                // Coarsen for extremely large inputs; the index never exceeds 65536 records.
                if (points.size() >= 65536) {
                    size_t write = 1;
                    for (size_t i = 2;i < points.size();i += 2) points[write++] = points[i];
                    points.resize(write); stride *= 2;
                }
                next = end+stride;
            }
            return true;
        },[&] { return progress.cancel.load(); },error,editorUtf8);
    if (!ok) return false;
    lineEnd_ = {at,cr}; lineStride_ = stride; linesAppend_ = false;
    if (cr) { ++at.line; at.column = 1; }
    lineCount_ = at.line; lines_ = std::move(points); linesReady_ = true;
    firstLineEnding_ = firstEol.mode();
    return true;
}
bool DiskDocument::location(uint64_t byte,Location &result,Progress &progress,std::string &error) const {
    if (byte > size_) { error = "字节位置超出文件。"; return false; }
    if (!buildLineIndex(progress,error)) return false;
    auto it = std::upper_bound(lines_.begin(),lines_.end(),byte,[](uint64_t p,const LinePoint &v) { return p < v.at.byte; });
    if (it != lines_.begin()) --it;
    auto at = it->at; bool cr = it->cr;
    const bool ok = TextEncoding::scan([this](uint64_t p,size_t n,std::string &b,std::string &e) { return read(p,n,b,e); },
        size_,at.byte,encoding_,[&](uint32_t cp,uint64_t begin,uint64_t end) {
            before(at,cr,cp,begin);
            if (byte < end) return false;
            after(at,cr,cp,end); progress.bytes = end;
            return true;
        },[&] { return progress.cancel.load(); },error,true);
    if (at.byte == size_ && cr) { ++at.line; at.column = 1; }
    result = at; return ok;
}
bool DiskDocument::linePosition(uint64_t line,uint64_t column,Location &result,Progress &progress,std::string &error) const {
    if (!line || !column) { error = "行和列从 1 开始。"; return false; }
    if (progress.cancel) { error = "行列定位已取消。"; return false; }
    if (!buildLineIndex(progress,error)) return false;
    line = std::min(line,lineCount_);
    auto it = std::lower_bound(lines_.begin(),lines_.end(),std::pair<uint64_t,uint64_t>{line,column},
        [](const LinePoint &p,const auto &v) { return std::pair<uint64_t,uint64_t>{p.at.line,p.at.column} < v; });
    if (it != lines_.begin()) --it;
    auto at = it->at; bool cr = it->cr;
    auto cached = lineStarts_.upper_bound(line);
    if (cached != lineStarts_.begin()) {
        --cached;
        if (cached->second >= at.byte) { at = {cached->second,cached->first,1}; cr = false; }
    }
    if (!cr && at.line == line && at.column == column) { result = at; return true; }
    const bool ok = TextEncoding::scan([this](uint64_t p,size_t n,std::string &b,std::string &e) { return read(p,n,b,e); },
        size_,at.byte,encoding_,[&](uint32_t cp,uint64_t begin,uint64_t end) {
            before(at,cr,cp,begin);
            if (!cr) cacheLineStart(at);
            if (at.line >= line && (at.column >= column || cp == '\r' || cp == '\n')) return false;
            after(at,cr,cp,end); progress.bytes = end;
            return true;
        },[&] { return progress.cancel.load(); },error,true);
    if (at.byte == size_ && cr) { ++at.line; at.column = 1; }
    result = at; return ok;
}
bool DiskDocument::setOriginalCharset(bool value,std::string &error) {
    if (value == originalCharset_) return true;
    const bool old = originalCharset_; originalCharset_ = value;
    if (!persist(pieces_,size_,modified_,error)) { originalCharset_ = old; return false; }
    return true;
}
bool DiskDocument::reinterpretEncoding(const std::string &encoding,Progress &progress,std::string &error,bool originalCharset) {
    if (following()) { error = "请先停止日志跟随。"; return false; }
    if (!TextEncoding::supported(encoding)) { error = "编码不受支持。"; return false; }
    const auto old = encoding_; const auto oldBom = bom_; const bool oldCharset = originalCharset_;
    const auto checkpoint = changeHistory_ ? changeHistory_->checkpoint() : 0;
    std::string beforeHash;
    auto textHash = [&](std::string &value) {
        picosha2::hash256_one_by_one hash;
        if (!TextEncoding::scan([this](uint64_t p,size_t n,std::string &b,std::string &e) { return read(p,n,b,e); },
            size_,contentStart(),encoding_,[&](uint32_t cp,uint64_t,uint64_t) {
                const unsigned char bytes[]{static_cast<unsigned char>(cp),static_cast<unsigned char>(cp>>8),
                    static_cast<unsigned char>(cp>>16),static_cast<unsigned char>(cp>>24)};
                hash.process(bytes,bytes+4); return true;
            },[&] { return progress.cancel.load(); },error)) return false;
        hash.finish(); value = picosha2::get_hash_hex_string(hash); return true;
    };
    if (changeHistory_ && !changeHistory_->sourceBytes() && !binary_ && !textHash(beforeHash)) return false;
    historyPositions_.reset();
    encoding_ = encoding; bom_ = 0;
    std::string bytes,bom;
    if (!encodeDiskFragment("",encoding,bytes,error) || !TextEncoding::encode("",encoding,bom,error)) { encoding_ = old; bom_ = oldBom; return false; }
    if (!bom.empty() && read(0,static_cast<size_t>(std::min<uint64_t>(bom.size(),size_)),bytes,error) && bytes == bom) bom_ = bom.size();
    linesReady_ = false; linesAppend_ = false;
    const bool oldBinary = binary_; binary_ = false;
    bool prepared = buildLineIndex(progress,error,false);
    if (prepared && changeHistory_ && !changeHistory_->sourceBytes()) {
        std::string afterHash;
        const auto positions = historyPositions(progress,error);
        prepared = positions && textHash(afterHash);
        if (prepared && beforeHash != afterHash)
            changeHistory_->replace(0,changeHistory_->length(),positions->size());
    }
    originalCharset_ = originalCharset;
    if (!prepared || !persist(pieces_,size_,modified_,error)) {
        rollbackChange(checkpoint);
        binary_ = oldBinary;
        encoding_ = old; bom_ = oldBom; originalCharset_ = oldCharset; linesReady_ = false; historyPositions_.reset(); return false;
    }
    detection_ = {}; detection_.encoding = encoding_;
    searchText_.reset();
    return true;
}
