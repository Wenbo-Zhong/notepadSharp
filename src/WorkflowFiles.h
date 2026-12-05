#pragma once
#include "Settings.h"
#include "TextAlgorithms.h"
#include <filesystem>
#include <algorithm>
#include <functional>

inline std::string workflowExtension(const std::string &configured,const std::string &fallback) {
    if (configured.empty()) return fallback;
    return configured.front() == '.' ? configured : "."+configured;
}
inline bool validWorkflowExtension(const std::string &extension) {
    return extension.empty() || (extension != "." &&
        extension.find_first_of("/\\:*?<>| \t\r\n\0",0,14) == std::string::npos);
}
inline bool matchesWorkflowExtension(const std::string &path,const std::string &configured) {
    if (configured.empty()) return false;
    const auto actual = std::filesystem::u8path(path).extension().u8string();
    return unicodeFold(actual) == unicodeFold(workflowExtension(configured,{}));
}
inline std::string workflowFilter(const std::string &label,const std::string &configured,const std::string &fallback) {
    const auto extension = workflowExtension(configured,fallback);
    return label+" (*"+extension+")|*"+extension+"|XML (*.xml)|*.xml|所有文件|*";
}
inline std::string workflowSavePath(std::string path,const std::string &configured,const std::string &fallback) {
    if (!path.empty() && std::filesystem::u8path(path).extension().empty()) path += workflowExtension(configured,fallback);
    return path;
}
inline std::string fileDialogDirectory(const EditorSettings &settings,const std::string &currentFile,
    const std::string &workingDirectory,const std::function<std::string(const std::string &)> &expand = {}) {
    const auto existing = [](const std::string &path) {
        std::error_code ec;
        return !path.empty() && std::filesystem::is_directory(std::filesystem::u8path(path),ec);
    };
    std::string preferred;
    if (settings.openSaveDirectoryMode == 1) preferred = settings.lastDialogDirectory;
    else if (settings.openSaveDirectoryMode == 2)
        preferred = expand ? expand(settings.defaultDialogDirectory) : settings.defaultDialogDirectory;
    else if (!currentFile.empty()) preferred = std::filesystem::u8path(currentFile).parent_path().u8string();
    if (existing(preferred)) return preferred;
    if (existing(workingDirectory)) return workingDirectory;
    std::error_code ec;
    return std::filesystem::current_path(ec).u8string();
}
