#pragma once
#include "DiskSelections.h"

// Bounded native-control context with invisible source gaps. Original pieces keep
// their encoded bytes; only Scintilla's inserted text is encoded again.
class DiskNativeBuffer {
public:
    bool prepare(const DiskDocument &source,const DiskSelections &selection,const ResourceLimits &limits,
        DiskDocument::Progress &progress,std::string &error,uint64_t followingLines = 2);
    struct Span { uint64_t source; size_t length; };
    std::vector<Span> originalSpans() const;
    const std::string &text() const { return text_; }
    intptr_t local(uint64_t original) const;
    uint64_t raw(intptr_t position) const;
    bool insert(intptr_t position,const std::string &text,std::string &error);
    bool erase(intptr_t position,intptr_t length,std::string &error);
    bool apply(DiskDocument &target,DiskDocument::Progress &progress,std::string &error) const;
    std::unique_ptr<DiskDocument::Adoption> prepareAdoption(const DiskDocument &target,
        DiskDocument::Progress &progress,std::string &error) const;
    bool changed() const { return changed_; }
    std::vector<DiskEditSpan> edits() const;
private:
    bool rewrite(DiskDocument &target,DiskDocument::Progress &progress,std::string &error) const;
    struct Data {
        std::string bytes,text;
        std::vector<std::pair<size_t,size_t>> checkpoints;
        uint64_t source = 0;
        bool original = false;
    };
    struct Piece {
        std::shared_ptr<Data> data;
        size_t begin = 0,end = 0;
        uint64_t gap = 0,gapBegin = 0;
        size_t length() const { return end-begin; }
    };
    std::shared_ptr<Data> decode(std::string bytes,uint64_t source,bool original,std::string &error) const;
    size_t byte(const Data &data,size_t utf8) const;
    uint64_t bytes(const Piece &piece) const;
    bool split(size_t position,size_t &index,std::string &error);
    std::string encoding_,version_,text_;
    std::vector<Piece> pieces_;
    mutable std::vector<uint64_t> rawEnds_;
    mutable std::vector<size_t> visibleEnds_;
    uint64_t budget_ = 0,inserted_ = 0,insertedBytes_ = 0;
    uint64_t originalSize_ = 0;
    bool changed_ = false;
};
