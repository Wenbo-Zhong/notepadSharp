#pragma once
#include <string>
#include <vector>
#include "ResourceLimits.h"
#include "DiskDocument.h"
#include <thread>
struct PathCompletion {
    size_t prefixBytes = 0;
    std::vector<std::string> candidates;
    std::string error;
};
PathCompletion completeFilePath(const std::string &beforeCaret,const std::string &baseDirectory,bool explicitRequest,
    const ResourceLimits &limits = {},const std::atomic<bool> *cancel = nullptr);
class PathCompletionJob {
    std::thread worker_;
    std::atomic<bool> done_{false};
public:
    std::atomic<bool> cancel{false};
    PathCompletion result;
    PathCompletionJob(std::string input,std::string base,ResourceLimits limits);
    PathCompletionJob(std::unique_ptr<DiskDocument> snapshot,uint64_t caret,std::string base,ResourceLimits limits);
    ~PathCompletionJob();
    bool done() const { return done_; }
};
