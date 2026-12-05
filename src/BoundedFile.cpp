#include "AtomicFile.h"
#include <filesystem>
#include <fstream>
#include <algorithm>

bool readFileBounded(const std::string &path,size_t limit,std::string &bytes,std::string &error) {
    bytes.clear(); error.clear();
    std::ifstream in(std::filesystem::u8path(path),std::ios::binary);
    if (!in) { error = "无法读取文件。"; return false; }
    char buffer[65536];
    while (in) {
        in.read(buffer,sizeof(buffer));
        const size_t count = static_cast<size_t>(in.gcount());
        if (count > limit-bytes.size()) { bytes.clear(); error = "文件超过读取限额。"; return false; }
        bytes.append(buffer,count);
    }
    if (in.bad()) { bytes.clear(); error = "读取文件失败。"; return false; }
    return true;
}
