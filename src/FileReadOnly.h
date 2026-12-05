#pragma once
#include <filesystem>
#include <string>
#include <system_error>
#ifdef _WIN32
#include <windows.h>
#endif

// File attributes are independent of the user's editor-only read-only setting.
inline bool fileReadOnly(const std::string &name,bool &value,std::string &error) {
    error.clear(); value = false;
    if (name.empty()) return true;
    const auto path = std::filesystem::u8path(name);
#ifdef _WIN32
    const auto attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        const auto code = GetLastError();
        if (code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND) return true;
        error = std::system_category().message(code); return false;
    }
    value = (attributes & FILE_ATTRIBUTE_READONLY) != 0;
#else
    std::error_code ec;
    const auto status = std::filesystem::status(path,ec);
    if (ec == std::errc::no_such_file_or_directory) return true;
    if (ec) { error = ec.message(); return false; }
    constexpr auto writable = std::filesystem::perms::owner_write | std::filesystem::perms::group_write |
        std::filesystem::perms::others_write;
    value = (status.permissions() & writable) == std::filesystem::perms::none;
#endif
    return true;
}

inline bool toggleFileReadOnly(const std::string &name,bool &value,std::string &error) {
    if (name.empty()) { error = "请先保存当前文件。"; return false; }
    if (!fileReadOnly(name,value,error)) return false;
    const auto path = std::filesystem::u8path(name);
#ifdef _WIN32
    const auto attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES ||
        !SetFileAttributesW(path.c_str(),attributes ^ FILE_ATTRIBUTE_READONLY)) {
        error = "修改文件只读属性失败："+std::system_category().message(GetLastError()); return false;
    }
#else
    std::error_code ec;
    // Enabling removes write access; disabling grants only the owner write access.
    // Other permission bits (including execute) are kept unchanged.
    std::filesystem::permissions(path,value ? std::filesystem::perms::owner_write :
        std::filesystem::perms::owner_write | std::filesystem::perms::group_write | std::filesystem::perms::others_write,
        value ? std::filesystem::perm_options::add : std::filesystem::perm_options::remove,ec);
    if (ec) { error = "修改文件只读属性失败："+ec.message(); return false; }
#endif
    return fileReadOnly(name,value,error);
}
