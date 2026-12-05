#pragma once
#include <string>
#include "StreamArtifacts.h"
#include "ResourceLimits.h"
#include "CompletionSettings.h"
#include <fstream>
#include <vector>
#include <thread>
struct CallTip {
    struct Overload { std::string text; size_t highlightStart = 0,highlightEnd = 0; };
    size_t position = 0, highlightStart = 0, highlightEnd = 0;
    std::string text;
    std::vector<Overload> overloads;
    size_t selected = 0;
    void select(int direction);
};
struct ApiDefinitions {
    bool ignoreCase = false;
    char start = '(',stop = ')',separator = ',',terminal = ';';
    std::string additionalWordChars;
    struct Keyword { std::string name; bool function = false; std::vector<std::string> signatures; };
    std::vector<Keyword> keywords;
};
bool parseApiDefinitions(const std::string &api,ApiDefinitions &definitions,std::string &error,
    const ResourceLimits &limits = {});
// A lightweight signature helper, independent of editor widgets.
CallTip functionCallTip(const std::string &text, size_t caret, const std::string &language,
                        const std::string &api = {});
bool validateApiSignatures(const std::string &api,const ResourceLimits &limits = {});
bool documentWordCandidates(const TextEncoding::ByteReader &read,uint64_t size,
    const std::string &prefix,const std::string &keywords,const ResourceLimits &limits,
    DiskDocument::Progress &progress,std::vector<std::string> &candidates,std::string &error,
    const CompletionSettings &settings = {},const std::string &api = {});
bool functionCallTip(const DiskDocument &document,const StreamArtifacts::PrintSnapshot &text,
    uint64_t caret,const std::string &language,const std::string &api,const ResourceLimits &limits,
    DiskDocument::Progress &progress,CallTip &tip,std::string &error);
class CompletionJob {
    std::thread worker_;
    std::atomic<bool> done_{false};
public:
    DiskDocument::Progress progress;
    CallTip tip;
    std::vector<std::string> candidates;
    std::string error;
    uint64_t pageBegin = 0;
    CompletionJob(std::unique_ptr<DiskDocument> document,uint64_t caret,uint64_t begin,
        std::string prefix,std::string keywords,std::string language,std::string api,
        bool callTip,bool automatic,ResourceLimits limits,CompletionSettings settings = {});
    ~CompletionJob();
    bool done() const { return done_; }
};
// Captured in small slices on the UI thread, then consumed by the common worker.
class OrdinaryCompletionCapture {
    std::string directory_,path_;
    std::ofstream output_;
public:
    uint64_t captured = 0,size = 0;
    OrdinaryCompletionCapture(uint64_t length,const std::string &suffix,std::string &error);
    ~OrdinaryCompletionCapture();
    bool append(const std::string &bytes,std::string &error);
    std::unique_ptr<DiskDocument> finish(DiskDocument::Progress &progress,std::string &error);
};
