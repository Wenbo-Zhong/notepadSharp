#pragma once
#include <filesystem>
#include <string>

inline std::string documentWindowTitle(const std::string &path,const std::string &bufferName,
    bool modified,bool shortTitle,bool paged = false) {
    const auto identity = path.empty() ? bufferName :
        shortTitle ? std::filesystem::u8path(path).filename().u8string() : path;
    return (modified ? "*" : "")+identity+(paged ? " [分页]" : "")+" - NotepadSharp";
}
