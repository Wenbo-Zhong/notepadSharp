#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "AtomicFile.h"

// Scintilla's sparse ChangeHistory, addressed in UTF-8 bytes. No document text
// is retained here. The journal replays the same save/detach/undo transitions.
class DiskChangeHistory {
public:
    struct Span { uint64_t begin = 0,end = 0; unsigned edition = 0; bool deletion = false; };
    struct Edit {
        uint64_t begin = 0,removed = 0,inserted = 0;
        // Native page notifications may overlap earlier edits. Retain their
        // actual UTF-8 coordinates instead of inferring them from final bytes.
        uint64_t textBegin = UINT64_MAX,textRemoved = 0,textInserted = 0;
    };
    explicit DiskChangeHistory(uint64_t length);
    ~DiskChangeHistory();
    size_t position() const;
    size_t checkpoint() const;
    uint64_t length() const;
    bool sourceBytes() const;
    void seed(const std::vector<Span> &spans);
    bool descendsFrom(const DiskChangeHistory &before) const;
    void replace(uint64_t begin,uint64_t removed,uint64_t inserted);
    void move(size_t position);
    void save();
    void appendOriginal(uint64_t begin,uint64_t length);
    void rollback(size_t checkpoint);
    std::unique_ptr<DiskChangeHistory> clone() const;
    std::vector<Span> spans(uint64_t begin,uint64_t end) const;
    bool write(const FileByteSink &sink) const;
    static std::unique_ptr<DiskChangeHistory> read(const std::string &path,uint64_t expectedLength,
        const std::function<bool()> &cancel,std::string &error);
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
