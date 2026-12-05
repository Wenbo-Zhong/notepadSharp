#pragma once
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <string>
#include "TextEncoding.h"

inline std::string filenameAtCaret(const std::string &line,size_t caret,const std::string &selection) {
    if (selection.find_first_of("\\/") != std::string::npos) return selection;
    caret = std::min(caret,line.size());
    size_t begin = caret,end = caret;
    const auto leftDelimiter = [](char c) { return std::string(" \t[(\"<>").find(c) != std::string::npos; };
    const auto rightDelimiter = [](char c) { return std::string(" \t:()[]<>\"\r\n").find(c) != std::string::npos || !c; };
    while (begin && (begin == line.size() || !leftDelimiter(line[begin]))) --begin;
    if (begin < line.size() && leftDelimiter(line[begin])) ++begin;
    while (end < line.size() && !rightDelimiter(line[end])) ++end;
    return begin <= end ? line.substr(begin,end-begin) : std::string();
}
inline bool filenameAtCaret(const TextEncoding::ByteReader &read,uint64_t size,uint64_t caret,uint64_t maximum,
    std::string &word,std::string &error) {
    caret = std::min(caret,size);
    const auto begin = caret > maximum ? caret-maximum : 0;
    const auto end = std::min(size,caret+maximum);
    std::string text;
    if (!read(begin,static_cast<size_t>(end-begin),text,error)) return false;
    // Bound to the current line before applying the original asymmetric delimiters.
    size_t local = static_cast<size_t>(caret-begin);
    const auto newline = local ? text.find_last_of("\r\n",local-1) : std::string::npos;
    const auto lineBegin = newline == std::string::npos ? 0 : newline+1;
    const auto lineEnd = text.find_first_of("\r\n",local);
    const auto line = text.substr(lineBegin,lineEnd == std::string::npos ? lineEnd : lineEnd-lineBegin);
    size_t a = local-lineBegin,b = a;
    while (a && (a == line.size() || std::string(" \t[(\"<>").find(line[a]) == std::string::npos)) --a;
    if (a < line.size() && std::string(" \t[(\"<>").find(line[a]) != std::string::npos) ++a;
    while (b < line.size() && line[b] && std::string(" \t:()[]<>\"\r\n").find(line[b]) == std::string::npos) ++b;
    if ((b > a && b-a > maximum) || (begin && lineBegin == 0 && a == 0) ||
        (end < size && lineEnd == std::string::npos && b == line.size())) {
        error = "光标处的路径超过工具输入资源预算。"; return false;
    }
    word = a <= b ? line.substr(a,b-a) : std::string(); return true;
}
inline std::string expandPathEnvironment(const std::string &input) {
    std::string result;
    for (size_t i = 0;i < input.size();) {
        if (input[i] == '%') {
            const auto end = input.find('%',i+1);
            if (end != std::string::npos) {
                const auto key = input.substr(i+1,end-i-1);
                if (const char *value = std::getenv(key.c_str())) result += value;
                else result.append(input,i,end-i+1);
                i = end+1; continue;
            }
        }
        result += input[i++];
    }
    return result;
}
inline bool resolveSelectedPath(const std::string &word,const std::string &currentFile,
    bool fileOnly,std::string &target,std::string &error) {
    error.clear();
    if (word.empty() || word.find('\0') != std::string::npos || word.find_first_of("\r\n") != std::string::npos) {
        error = "光标处没有一个有效文件路径。"; return false;
    }
    std::error_code ec;
    auto path = std::filesystem::u8path(expandPathEnvironment(word));
    if (!std::filesystem::exists(path,ec)) {
        // Original relative retry concatenates the unexpanded selected spelling.
        auto directory = currentFile.empty() ? std::filesystem::current_path(ec) : std::filesystem::u8path(currentFile).parent_path();
        path = directory/std::filesystem::u8path(word);
    }
    if (!(fileOnly ? std::filesystem::is_regular_file(path,ec) : std::filesystem::exists(path,ec)) || ec) {
        error = "要打开的路径不存在："+path.u8string(); return false;
    }
    target = std::filesystem::absolute(path,ec).lexically_normal().u8string();
    if (ec) { error = "无法解析路径："+path.u8string(); return false; }
    return true;
}
