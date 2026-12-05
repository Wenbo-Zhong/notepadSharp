#include "ConfigurationPublication.h"
#include "AtomicFile.h"
#include <atomic>
#include <chrono>
#include <filesystem>

bool ConfigurationPublication::prepare(const std::string &target,const std::string &bytes,size_t budget,std::string &error) {
    error.clear();
    if (published || target.empty() || bytes.size() > budget) {
        error = "配置发布未准备好或超过资源预算。"; return false;
    }
    ConfigurationPublication next; next.path = target; next.replacement = bytes;
    std::error_code ec;
    const auto status = std::filesystem::symlink_status(std::filesystem::u8path(target),ec);
    if (ec && ec != std::errc::no_such_file_or_directory) {
        error = "无法检查配置文件："+ec.message(); return false;
    }
    next.existed = std::filesystem::exists(status);
    if (next.existed && (!std::filesystem::is_regular_file(status) ||
        !readFileBounded(target,budget,next.previous,error))) {
        if (error.empty()) error = "配置路径不是普通文件。";
        return false;
    }
    *this = std::move(next); return true;
}
bool ConfigurationPublication::publish(std::string &error) {
    if (path.empty() || published) { error = "配置发布未准备好。"; return false; }
    published = existed ? replaceFileChecked(path,previous,replacement,error) :
        createFileExclusive(path,replacement,error);
    return published;
}
bool ConfigurationPublication::rollback(std::string &error) {
    if (!published) return true;
    if (existed) {
        if (!replaceFileChecked(path,replacement,previous,error)) return false;
    } else {
        static std::atomic<uint64_t> sequence{0};
        const auto quarantine = path+".rollback-"+std::to_string(
            std::chrono::steady_clock::now().time_since_epoch().count())+"-"+std::to_string(++sequence);
        if (!renameFileChecked(path,quarantine,replacement,error)) return false;
        std::error_code ec;
        if (!std::filesystem::remove(std::filesystem::u8path(quarantine),ec)) {
            error = "配置原位置已恢复为空，但临时回滚文件无法清理："+ec.message(); return false;
        }
    }
    published = false; return true;
}
