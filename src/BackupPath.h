#pragma once
#include "Settings.h"
#include <cstdlib>
#include <ctime>
#include <filesystem>

// NppIO.cpp: simple backups are filename.bak; verbose backups use
// nppBackup/filename.YYYY-MM-DD_HHMMSS.bak unless a custom directory is selected.
inline bool backupFilePath(const std::string &source,const EditorSettings &settings,
    std::string &result,std::string &error,std::time_t timestamp = std::time(nullptr)) {
    namespace fs = std::filesystem;
    error.clear();
    if (!settings.backupOnSave || settings.backupMode == 0) { result.clear(); return true; }
    if (settings.backupMode < 0 || settings.backupMode > 2) { error = "备份方式无效。"; return false; }
    std::error_code ec;
    const auto input = fs::absolute(fs::u8path(source),ec).lexically_normal();
    if (ec) { error = "备份源路径无效。"; return false; }
    fs::path directory = input.parent_path();
    if (settings.backupUseDirectory && !settings.backupDirectory.empty()) {
        std::string expanded;
        const auto &value = settings.backupDirectory;
        for (size_t i = 0;i < value.size();) {
            const auto end = value[i] == '%' ? value.find('%',i+1) : std::string::npos;
            if (end != std::string::npos) {
                const auto key = value.substr(i+1,end-i-1);
                if (const char *environment = std::getenv(key.c_str())) expanded += environment;
                else expanded.append(value,i,end-i+1);
                i = end+1;
            } else expanded += value[i++];
        }
        directory = fs::absolute(fs::u8path(expanded),ec).lexically_normal();
        if (ec) { error = "自定义备份目录无效。"; return false; }
    } else if (settings.backupMode == 2) directory /= "nppBackup";
    std::string name = input.filename().u8string();
    if (settings.backupMode == 2) {
        std::tm date{};
#ifdef _WIN32
        if (localtime_s(&date,&timestamp)) { error = "无法确定备份时间。"; return false; }
#else
        if (!localtime_r(&timestamp,&date)) { error = "无法确定备份时间。"; return false; }
#endif
        char formatted[32]{};
        if (!std::strftime(formatted,sizeof(formatted),"%Y-%m-%d_%H%M%S",&date)) {
            error = "无法格式化备份时间。"; return false;
        }
        name += "."; name += formatted;
    }
    result = (directory/(name+".bak")).u8string(); return true;
}
