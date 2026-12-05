#pragma once
#include "Comparison.h"
#include "DiskDocument.h"
#include <array>

// Snapshot comparison. No file-sized text buffer; every displayed page is bounded.
class DiskComparison {
    std::array<std::unique_ptr<DiskDocument>,2> documents_;
    std::array<std::string,2> targets_;
    std::vector<DiffHunk> hunks_;
    bool valid_ = false;
    ResourceLimits limits_;
public:
    static std::unique_ptr<DiskComparison> open(const std::string &left,const std::string &right,
        const std::string &cacheRoot,DiskDocument::Progress &progress,std::string &error,const ResourceLimits &limits = {});
    static std::unique_ptr<DiskComparison> openBuffer(const std::string &text,const std::string &right,
        const std::string &cacheRoot,DiskDocument::Progress &progress,std::string &error,const ResourceLimits &limits = {});
    static std::unique_ptr<DiskComparison> openSnapshot(const DiskDocument &source,const std::string &right,
        const std::string &cacheRoot,DiskDocument::Progress &progress,std::string &error,const ResourceLimits &limits = {});
    bool compare(DiskDocument::Progress &progress,std::string &error);
    bool merge(const std::vector<size_t> &selected,bool leftToRight,DiskDocument::Progress &progress,std::string &error);
    bool save(size_t side,DiskDocument::Progress &progress,std::string &error);
    bool saveAs(size_t side,const std::string &target,DiskDocument::Progress &progress,std::string &error);
    bool history(size_t side,bool redo,std::string &error);
    bool reinterpret(size_t side,const std::string &encoding,DiskDocument::Progress &progress,std::string &error);
    const DiskDocument &document(size_t side) const { return *documents_.at(side); }
    const std::vector<DiffHunk> &hunks() const { return hunks_; }
    const std::string &target(size_t side) const { return targets_.at(side); }
    bool valid() const { return valid_; }
    void acknowledge(size_t side) { documents_.at(side)->acknowledge(); }
    void discard() { for (auto &d : documents_) if (d) d->discard(); }
};
