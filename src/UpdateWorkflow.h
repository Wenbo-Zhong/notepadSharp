#pragma once
#include "DiskDocument.h"
#include "AtomicFile.h"
#include <functional>
#include <array>

struct UpdateRelease {
    std::string version,url,sha256,extension;
    uint64_t bytes = 0;
    bool available = false;
};
class UpdateClient {
public:
    using Transport = std::function<bool(const std::string &,const std::string &,uint64_t,
        const FileByteSink &,DiskDocument::Progress &,std::string &)>;
    static constexpr const char *Manifest =
        "https://raw.githubusercontent.com/Wenbo-Zhong/notepadSharp/main/updates/stable.xml";
    static constexpr uint64_t PackageLimit = 512ULL*1024*1024;
    explicit UpdateClient(Transport transport = {});
    static std::string platform();
    static std::string architecture();
    static bool validProxy(const std::string &proxy);
    static bool parse(const std::string &xml,const std::string &current,const std::string &platform,
        const std::string &architecture,UpdateRelease &release,std::string &error);
    bool check(const std::string &manifest,const std::string &proxy,const std::string &current,
        UpdateRelease &release,DiskDocument::Progress &progress,std::string &error) const;
    bool download(const UpdateRelease &release,const std::string &proxy,const std::string &target,
        DiskDocument::Progress &progress,std::string &error) const;
private:
    Transport transport_;
};
