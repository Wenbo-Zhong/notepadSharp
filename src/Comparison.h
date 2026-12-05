#pragma once
#include "ResourceLimits.h"
#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
struct DiffHunk {
    size_t leftStart = 0, leftEnd = 0, rightStart = 0, rightEnd = 0;
    size_t leftLine = 0, rightLine = 0;
};
bool compareText(const std::string &left,const std::string &right,std::vector<DiffHunk> &hunks,std::string &error,
                 const ResourceLimits &limits = {});
struct CompareFile {
    std::string path, raw, text, encoding;
    bool exists = false;
};
bool readCompareFile(const std::string &path,CompareFile &file,std::string &error,const ResourceLimits &limits = {});
bool saveCompareFile(CompareFile &file,const std::string &text,std::string &error,const ResourceLimits &limits = {});
struct DirectoryDifference {
    std::string relative, status;
    bool left = false, right = false;
};
class DirectoryComparison {
    std::thread worker_;
    std::atomic<bool> cancel_{false}, done_{false};
    std::atomic<size_t> compared_{0};
    std::mutex mutex_;
    std::vector<DirectoryDifference> entries_;
    std::string error_;
public:
    DirectoryComparison(std::string left,std::string right);
    ~DirectoryComparison();
    void cancel() { cancel_ = true; }
    void wait() { if (worker_.joinable()) worker_.join(); }
    bool done() const { return done_; }
    size_t compared() const { return compared_; }
    std::vector<DirectoryDifference> results(std::string &error);
};
