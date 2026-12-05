#include "Comparison.h"
#include "DiffLines.h"
#include "AtomicFile.h"
#include "TextEncoding.h"
#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <map>
#include <string_view>

namespace {
using Line = DiffLine;
std::vector<Line> lines(const std::string &text,size_t limit) {
    std::vector<Line> result;
    for (size_t start = 0,i = 0; i < text.size();) {
        start = i; while (i < text.size() && text[i] != '\r' && text[i] != '\n') ++i;
        if (i < text.size() && text[i++] == '\r' && i < text.size() && text[i] == '\n') ++i;
        result.push_back({start,i,std::string_view(text).substr(start,i-start)});
        if (result.size() > limit) break;
    }
    return result;
}
}
bool compareText(const std::string &left,const std::string &right,std::vector<DiffHunk> &hunks,std::string &error,const ResourceLimits &limits) {
    hunks.clear(); error.clear();
    if (!validateResourceLimits(limits) || left.size() > ResourceLimits::mib(limits.toolInputMiB) ||
        right.size() > ResourceLimits::mib(limits.toolInputMiB)) { error = "文本比较输入超过资源限额。"; return false; }
    const auto a = lines(left,static_cast<size_t>(limits.diffLines)), b = lines(right,static_cast<size_t>(limits.diffLines));
    return compareLines(a,b,left.size(),right.size(),hunks,error,{},limits);
}
bool readCompareFile(const std::string &path,CompareFile &file,std::string &error,const ResourceLimits &limits) {
    CompareFile next; next.path = path;
    std::error_code ec; const auto status = std::filesystem::symlink_status(std::filesystem::u8path(path),ec);
    if (status.type() == std::filesystem::file_type::not_found) { file = std::move(next); return true; }
    if (ec || !std::filesystem::is_regular_file(status)) { error = "比较只支持普通文件，不跟随符号链接。"; return false; }
    const auto size = std::filesystem::file_size(std::filesystem::u8path(path),ec);
    if (ec || !validateResourceLimits(limits) || size > ResourceLimits::mib(limits.toolInputMiB)) {
        error = "文本比较输入超过资源限额。"; return false;
    }
    std::ifstream in(std::filesystem::u8path(path),std::ios::binary);
    next.raw.resize(static_cast<size_t>(size));
    in.read(next.raw.data(),static_cast<std::streamsize>(size));
    if (!in || in.peek() != std::char_traits<char>::eof() || in.bad()) { error = "比较文件读取失败或读取时发生变化。"; return false; }
    next.exists = true;
    if (!TextEncoding::decode(next.raw,next.text,next.encoding,error)) return false;
    file = std::move(next); return true;
}
bool saveCompareFile(CompareFile &file,const std::string &text,std::string &error,const ResourceLimits &limits) {
    if (!validateResourceLimits(limits) || text.size() > ResourceLimits::mib(limits.toolOutputMiB)) {
        error = "合并内容超过资源限额。"; return false;
    }
    std::string encoded;
    if (!TextEncoding::encodeEditorText(text,file.encoding.empty() ? "UTF-8" : file.encoding,encoded,error)) return false;
    if (!file.exists) {
        std::error_code ec;
        if (std::filesystem::exists(std::filesystem::symlink_status(std::filesystem::u8path(file.path),ec))) {
            error = "目标文件已在比较后创建；请重新比较。"; return false;
        }
        // Exclusive creation is handled by the checked writer.
    }
    if (!(file.exists ? replaceFileChecked(file.path,file.raw,encoded,error) : createFileExclusive(file.path,encoded,error))) return false;
    file.raw = std::move(encoded); file.text = text; file.exists = true;
    if (file.encoding.empty()) file.encoding = "UTF-8";
    return true;
}
DirectoryComparison::DirectoryComparison(std::string left,std::string right) {
    worker_ = std::thread([this,left = std::move(left),right = std::move(right)] {
        std::vector<DirectoryDifference> result;
        std::string error;
        try {
            namespace fs = std::filesystem;
            std::map<std::string,std::pair<fs::file_type,fs::file_type>> entries;
            for (int side = 0; side < 2 && error.empty() && !cancel_; ++side) {
                const auto root = fs::u8path(side ? right : left);
                std::error_code ec;
                if (!fs::is_directory(fs::symlink_status(root,ec)) || ec) { error = "比较根路径不是普通可读目录。"; break; }
                fs::recursive_directory_iterator it(root,fs::directory_options::none,ec),end;
                while (it != end && !ec && !cancel_) {
                    auto type = it->symlink_status(ec).type();
                    if (ec) break;
                    const auto relative = it->path().lexically_relative(root).generic_u8string();
                    auto [item,inserted] = entries.try_emplace(relative,fs::file_type::not_found,fs::file_type::not_found);
                    (side ? item->second.second : item->second.first) = type;
                    if (entries.size() > 10000) { error = "目录比较最多 10000 个条目。"; break; }
                    it.increment(ec);
                }
                if (ec) error = "目录扫描失败：" + ec.message();
            }
            std::array<char,65536> a{},b{};
            for (const auto &entry : entries) {
                if (cancel_ || !error.empty()) break;
                const auto at = entry.second.first, bt = entry.second.second;
                DirectoryDifference item{entry.first,"",at != fs::file_type::not_found,bt != fs::file_type::not_found};
                if (at == fs::file_type::symlink || bt == fs::file_type::symlink) item.status = "符号链接（未读取）";
                else if (!item.left) item.status = "仅右侧";
                else if (!item.right) item.status = "仅左侧";
                else if (at != bt) item.status = "类型不同";
                else if (at == fs::file_type::directory) item.status = "目录";
                else if (at != fs::file_type::regular) item.status = "特殊文件（未读取）";
                else {
                    const auto ap = fs::u8path(left)/fs::u8path(entry.first), bp = fs::u8path(right)/fs::u8path(entry.first);
                    std::error_code ec;
                    if (!fs::is_regular_file(fs::symlink_status(ap,ec)) || ec ||
                        !fs::is_regular_file(fs::symlink_status(bp,ec)) || ec) {
                        item.status = "扫描后路径变化"; ++compared_; result.push_back(std::move(item)); continue;
                    }
                    const auto as = fs::file_size(ap,ec), bs = fs::file_size(bp,ec);
                    const auto am = fs::last_write_time(ap,ec), bm = fs::last_write_time(bp,ec);
                    if (ec) { item.status = "读取失败"; ++compared_; result.push_back(std::move(item)); continue; }
                    std::ifstream ai(ap,std::ios::binary), bi(bp,std::ios::binary);
                    item.status = ai && bi ? (as == bs ? "相同" : "内容不同") : "读取失败";
                    while (ai && bi && !cancel_ && item.status == "相同") {
                        ai.read(a.data(),a.size()); bi.read(b.data(),b.size());
                        if (ai.gcount() != bi.gcount() || !std::equal(a.begin(),a.begin()+ai.gcount(),b.begin())) { item.status = "内容不同"; break; }
                        if (ai.bad() || bi.bad()) { item.status = "读取失败"; break; }
                    }
                    if (fs::file_size(ap,ec) != as || fs::file_size(bp,ec) != bs ||
                        fs::last_write_time(ap,ec) != am || fs::last_write_time(bp,ec) != bm || ec)
                        item.status = "读取时文件变化";
                }
                ++compared_; result.push_back(std::move(item));
            }
            if (cancel_) error = "目录比较已取消，结果不完整。";
        } catch (const std::exception &e) { error = e.what(); }
        { std::lock_guard<std::mutex> lock(mutex_); entries_ = std::move(result); error_ = std::move(error); }
        done_ = true;
    });
}
DirectoryComparison::~DirectoryComparison() { cancel(); wait(); }
std::vector<DirectoryDifference> DirectoryComparison::results(std::string &error) {
    std::lock_guard<std::mutex> lock(mutex_); error = error_; return entries_;
}
