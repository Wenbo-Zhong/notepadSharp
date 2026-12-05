#pragma once
#include "PagedSession.h"

namespace SessionArchive {
inline constexpr const char *Magic = "NotepadSharpArchive1";
struct Loaded {
    std::string metadata;
    std::vector<std::unique_ptr<DiskDocument>> documents;
    ~Loaded();
    void release();
};
bool write(const std::string &path,const std::string &metadata,const std::vector<PagedSession> &states,
           const ResourceLimits &limits,DiskDocument::Progress &progress,std::string &error);
bool read(const std::string &path,const std::string &cacheRoot,Loaded &loaded,
          const ResourceLimits &limits,DiskDocument::Progress &progress,std::string &error);
}
