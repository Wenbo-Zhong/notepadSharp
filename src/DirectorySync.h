#pragma once
#include <atomic>
#include <cstdint>
#include <mutex>
#include <map>
#include <string>
#include <thread>
#include <vector>
enum class DirectorySyncMode { Copy, Mirror, TwoWay };
enum class DirectorySyncChoice { Left, Right, Conflict, Skip };
enum class DirectorySyncKind { Missing, File, Directory };
struct DirectorySyncEntry {
    DirectorySyncKind kind = DirectorySyncKind::Missing;
    std::string hash;
    uint64_t bytes = 0;
    bool operator==(const DirectorySyncEntry &other) const {
        return kind == other.kind && hash == other.hash && bytes == other.bytes;
    }
    bool operator!=(const DirectorySyncEntry &other) const { return !(*this == other); }
};
using DirectorySyncTree = std::map<std::string,DirectorySyncEntry>;
struct DirectorySyncOptions {
    DirectorySyncMode mode = DirectorySyncMode::Copy;
    bool rightToLeft = false;
    // The last committed transaction supplies the common baseline, including deletions.
    std::string statePath;
    size_t maxEntries = 100000;
};
struct DirectorySyncItem {
    std::string relative,sourceHash,targetHash;
    uint64_t bytes = 0;
    bool targetExists = false;
    DirectorySyncEntry left,right;
    DirectorySyncChoice choice = DirectorySyncChoice::Left;
};
struct DirectorySyncPlan {
    std::string sourceRoot,targetRoot;
    std::vector<DirectorySyncItem> files;
    DirectorySyncTree leftTree,rightTree;
    DirectorySyncOptions options;
    std::string stateBefore;
};
struct DirectorySyncProgress {
    std::atomic<bool> cancel{false};
    std::atomic<uint64_t> bytes{0};
    std::atomic<size_t> files{0};
};
struct DirectorySyncResult {
    std::vector<std::string> completed;
    std::string error,rollbackPath;
    bool rolledBack = false;
};
bool prepareDirectorySync(const std::string &source,const std::string &target,const std::vector<std::string> &relative,
                          DirectorySyncPlan &plan,DirectorySyncProgress &progress,std::string &error);
bool prepareDirectorySync(const std::string &left,const std::string &right,const DirectorySyncOptions &options,
                          DirectorySyncPlan &plan,DirectorySyncProgress &progress,std::string &error);
bool applyDirectorySync(const DirectorySyncPlan &plan,DirectorySyncProgress &progress,DirectorySyncResult &result);
// Refuses rollback when either published directory has changed since this transaction.
bool rollbackDirectorySync(const std::string &journal,DirectorySyncProgress &progress,DirectorySyncResult &result);
std::string directorySyncLastTransaction(const std::string &statePath);
std::string directorySyncStatePath(const std::string &stateDirectory,const std::string &left,const std::string &right);
std::string directorySyncDescription(const DirectorySyncItem &item);
// Both preparation (full hashes) and checked file copying run off the UI thread.
class DirectorySyncJob {
    std::thread worker_;
    std::atomic<bool> done_{false};
    DirectorySyncPlan plan_;
    DirectorySyncResult result_;
public:
    DirectorySyncProgress progress;
    DirectorySyncJob(std::string source,std::string target,std::vector<std::string> relative);
    DirectorySyncJob(std::string left,std::string right,DirectorySyncOptions options);
    explicit DirectorySyncJob(DirectorySyncPlan plan);
    explicit DirectorySyncJob(std::string rollbackPath);
    ~DirectorySyncJob();
    bool done() const { return done_; }
    void cancel() { progress.cancel = true; }
    // Results may be read only after done().
    const DirectorySyncPlan &plan() const { return plan_; }
    const DirectorySyncResult &result() const { return result_; }
};
