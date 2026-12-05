#pragma once
#include <cstdint>
#include <filesystem>
#include <string>

struct FileStamp {
    bool exists = false;
    int64_t time = 0;
    uintmax_t size = 0;
    static FileStamp read(const std::string &path) {
        FileStamp stamp;
        std::error_code error;
        const auto source = std::filesystem::u8path(path);
        const auto time = std::filesystem::last_write_time(source,error);
        if (error) return stamp;
        const auto size = std::filesystem::file_size(source,error);
        if (error) return stamp;
        stamp.exists = true; stamp.time = time.time_since_epoch().count(); stamp.size = size;
        return stamp;
    }
    bool operator==(const FileStamp &other) const {
        return exists == other.exists && time == other.time && size == other.size;
    }
    bool operator!=(const FileStamp &other) const { return !(*this == other); }
};
