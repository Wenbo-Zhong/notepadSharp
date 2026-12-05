#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "AtomicFile.h"
#include "ResourceLimits.h"

struct HistoryEntry {
    std::string id, source, encoding, key;
    int64_t timestamp = 0;
    uintmax_t size = 0;
    bool recovery = false;
    bool raw = false;
};
struct HistoryPolicy {
    int versions = 10, days = 30, totalMiB = 256;
};
class VersionHistory {
public:
    explicit VersionHistory(std::string directory,uint64_t memoryBudget = ResourceLimits::mib(ResourceLimits{}.recoverySnapshotMiB));
    std::vector<HistoryEntry> list() const;
    bool capture(const std::string &source, const std::string &key, const std::string &encoding,
                 const std::string &bytes, bool recovery, const HistoryPolicy &policy, std::string &error);
    bool read(const std::string &id, HistoryEntry &entry, std::string &bytes, std::string &error) const;
    bool stream(const std::string &id,HistoryEntry &entry,const FileByteSink &sink,std::string &error) const;
    bool captureStream(const std::string &source,const std::string &key,const std::string &encoding,
                       uint64_t size,const FileStreamWriter &writer,bool recovery,
                       const HistoryPolicy &policy,std::string &error);
    bool remove(const std::string &id, std::string &error);
    bool prune(const HistoryPolicy &policy, std::string &error);
private:
    std::string directory_;
    uint64_t memoryBudget_;
};
