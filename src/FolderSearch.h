#pragma once
#include "App.h"
#include "DiskDocument.h"
#include <atomic>
#include <mutex>
#include <thread>

struct FolderSnapshot {
    int doc = 0;
    std::string path, text;
    bool readOnly = false;
    std::shared_ptr<DiskDocument> disk;
    std::string diskVersion;
};
struct FolderReplacement {
    int doc = 0;
    std::string path, before, after;
    std::vector<size_t> results;
    struct Preview {
        std::unique_ptr<DiskDocument> document;
        ~Preview() { if (document) document->discard(); }
    };
    std::shared_ptr<Preview> spool;
    size_t memoryLimit = 256*1024*1024;
    std::string diskVersion;
};
struct FolderSearchReport {
    std::vector<SearchResult> hits;
    std::vector<FolderReplacement> replacements;
    std::string summary, error, limitReason;
    size_t files = 0, skipped = 0, bytes = 0, applied = 0, failed = 0;
    bool cancelled = false, limited = false, applying = false, preview = false;
    bool diskOnly = false;
    bool resultSearch = false;
};
// Materialize only when a previously closed preview target has since entered the normal editor.
bool materializeFolderReplacement(FolderReplacement &file,const std::string &current,std::string &error);
bool folderPathMatches(const std::string &relativePath, const std::string &patterns);
bool folderContainsPath(const FolderRequest &request,const std::string &path);
FolderSearchReport searchFolder(const FolderRequest &request, const std::vector<FolderSnapshot> &snapshots,
                               const std::atomic<bool> &cancel,
                               const std::function<void(const std::string &)> &progress = {});
FolderSearchReport replaceFolderFiles(const std::vector<FolderReplacement> &files, const std::atomic<bool> &cancel,
                                     const std::function<void(const std::string &)> &progress = {});
class FolderSearchTask {
public:
    FolderSearchTask(FolderRequest request, std::vector<FolderSnapshot> snapshots);
    explicit FolderSearchTask(std::vector<FolderReplacement> files);
    ~FolderSearchTask();
    void cancel() { cancelled_.store(true); }
    bool done() const { return done_.load(); }
    void wait();
    std::string progress() const;
    FolderSearchReport take();
private:
    std::atomic<bool> cancelled_{false}, done_{false};
    std::thread worker_;
    mutable std::mutex mutex_;
    std::string progress_;
    FolderSearchReport report_;
    void progress(const std::string &value);
};
