#include "PathCompletion.h"
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <chrono>
namespace fs = std::filesystem;
PathCompletion completeFilePath(const std::string &input,const std::string &base,bool explicitRequest,const ResourceLimits &limits,
    const std::atomic<bool> *cancel) {
    PathCompletion result;
    if (input.size() > ResourceLimits::mib(limits.completionMemoryMiB)) {
        result.error = "路径补全上下文超过内存预算。"; return result;
    }
    if (input.find('\0') != std::string::npos) { result.error = "路径补全上下文包含 NUL。"; return result; }
    size_t start = input.size();
    char quote = 0; size_t quotedStart = 0;
    for (size_t i = 0;i < input.size();++i) {
        if (cancel && cancel->load()) return {};
        const char c = input[i];
        if ((c == '"' || c == '\'') && (i == 0 || input[i-1] != '\\')) {
            if (!quote) { quote = c; quotedStart = i+1; } else if (quote == c) quote = 0;
        }
    }
    if (quote) start = quotedStart;
    else while (start && std::string(" \t\r\n\"'<>|=(){};").find(input[start-1]) == std::string::npos) --start;
    auto path = input.substr(start);
    if (!explicitRequest && path.find_first_of("/\\") == std::string::npos) return result;
    const auto separator = path.find_last_of("/\\");
    std::string directory = separator == std::string::npos ? "" : path.substr(0,separator+1);
    const auto prefix = separator == std::string::npos ? path : path.substr(separator+1);
    result.prefixBytes = prefix.size();
#ifdef _WIN32
    const char slash = path.find('\\') != std::string::npos ? '\\' : '/';
#else
    const char slash = '/';
    std::replace(directory.begin(),directory.end(),'\\','/');
#endif
    if (directory.compare(0,2,"~/") == 0) {
#ifdef _WIN32
        const auto *home = std::getenv("USERPROFILE");
#else
        const auto *home = std::getenv("HOME");
#endif
        if (!home) return result;
        directory = std::string(home)+directory.substr(1);
    }
    std::error_code ec;
    auto folder = directory.empty() ? fs::u8path(base) : fs::u8path(directory);
    if (folder.is_relative()) folder = fs::u8path(base)/folder;
    auto matches = [&](const std::string &name) {
        if (name.size() < prefix.size()) return false;
        for (size_t i = 0;i < prefix.size();++i) {
            auto a = name[i],b = prefix[i];
#ifdef _WIN32
            if (a >= 'A' && a <= 'Z') a += 'a'-'A';
            if (b >= 'A' && b <= 'Z') b += 'a'-'A';
#endif
            if (a != b) return false;
        }
        return true;
    };
    uint64_t used = 0; const auto budget = ResourceLimits::mib(limits.completionMemoryMiB);
    const auto deadline = std::chrono::steady_clock::now()+std::chrono::milliseconds(limits.completionTimeMs);
    for (fs::directory_iterator it(folder,ec),end;!ec && it != end;it.increment(ec)) {
        if (cancel && cancel->load()) return {};
        if (std::chrono::steady_clock::now() > deadline) { result.error = "路径补全超过时间预算。"; break; }
        auto name = it->path().filename().u8string();
        if (!matches(name) || name.find_first_of("\r\n\t") != std::string::npos) continue;
        if (fs::is_directory(it->symlink_status(ec))) name += slash;
        if (!ec) {
            const auto cost = name.size()+sizeof(std::string)*2+1;
            if (cost > budget-used) { result.error = "路径补全超过内存预算。"; break; }
            used += cost; result.candidates.push_back(std::move(name));
        }
    }
    if (ec) result.error = "路径补全读取目录失败："+ec.message();
    if (!result.error.empty()) result.candidates.clear();
    std::sort(result.candidates.begin(),result.candidates.end());
    return result;
}
PathCompletionJob::PathCompletionJob(std::string input,std::string base,ResourceLimits limits) {
    worker_ = std::thread([this,input = std::move(input),base = std::move(base),limits] {
        try { result = completeFilePath(input,base,true,limits,&cancel); }
        catch (const std::exception &e) { result.error = e.what(); }
        done_ = true;
    });
}
PathCompletionJob::PathCompletionJob(std::unique_ptr<DiskDocument> snapshot,uint64_t caret,std::string base,ResourceLimits limits) {
    worker_ = std::thread([this,snapshot = std::move(snapshot),caret,base = std::move(base),limits] {
        try {
            DiskDocument::Progress progress; DiskDocument::Location at,begin;
            progress.cancel.external = &cancel;
            // A snapshot is immutable; resolve the real line start even when
            // the caret's page begins in the middle of that line.
            std::string input;
            if (snapshot->location(caret,at,progress,result.error) &&
                snapshot->linePosition(at.line,1,begin,progress,result.error) &&
                snapshot->readText(begin.byte,caret,ResourceLimits::mib(limits.completionMemoryMiB),input,progress,result.error) && !cancel)
                result = completeFilePath(input,base,true,limits,&cancel);
        } catch (const std::exception &e) { result.error = e.what(); }
        done_ = true;
    });
}
PathCompletionJob::~PathCompletionJob() { cancel = true; if (worker_.joinable()) worker_.join(); }
