#pragma once
#include <cstdint>
#include <functional>
#include <string>
struct FollowUpdate {
    std::string text, error, encoding, bytes;
    bool reset = false, pending = false, missing = false;
    bool ready = true;
    size_t bytesRead = 0, bomBytes = 0;
};
class FileFollower {
public:
    bool start(const std::string &path, const std::string &encoding, std::string &error);
    bool startFrom(const std::string &path,const std::string &encoding,uint64_t offset,
                   const std::string &hash,const std::function<bool()> &cancelled,std::string &error);
    FollowUpdate poll(size_t maximumBytes = 1024 * 1024);
private:
    std::string path_, encoding_, prefix_, suffix_, partial_;
    uintmax_t offset_ = 0, identityA_ = 0, identityB_ = 0;
    int64_t time_ = 0;
    bool beginning_ = false, failed_ = false;
};
