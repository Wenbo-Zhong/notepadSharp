#include "FileFollower.h"
#include "TextEncoding.h"
#include "picosha2.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <sys/stat.h>
#endif
namespace fs = std::filesystem;
namespace {
struct State { uintmax_t size = 0, a = 0, b = 0; int64_t time = 0; };
bool state(const fs::path &path,State &s) {
#ifdef _WIN32
    HANDLE file = CreateFileW(path.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                              nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    BY_HANDLE_FILE_INFORMATION info{};
    const bool ok = GetFileInformationByHandle(file,&info) && !(info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY);
    CloseHandle(file);
    if (!ok) return false;
    s.a = info.dwVolumeSerialNumber; s.b = (static_cast<uintmax_t>(info.nFileIndexHigh)<<32)|info.nFileIndexLow;
    s.size = (static_cast<uintmax_t>(info.nFileSizeHigh)<<32)|info.nFileSizeLow;
    s.time = static_cast<int64_t>((static_cast<uint64_t>(info.ftLastWriteTime.dwHighDateTime)<<32)|info.ftLastWriteTime.dwLowDateTime);
#else
    struct stat info{};
    if (::stat(path.c_str(),&info) != 0 || !S_ISREG(info.st_mode)) return false;
    s.a = info.st_dev; s.b = info.st_ino; s.size = static_cast<uintmax_t>(info.st_size);
    std::error_code ec;
    s.time = static_cast<int64_t>(fs::last_write_time(path,ec).time_since_epoch().count());
    if (ec) return false;
#endif
    return true;
}
bool range(std::ifstream &in,uintmax_t offset,size_t size,std::string &value) {
    in.clear(); in.seekg(static_cast<std::streamoff>(offset));
    value.assign(size,'\0');
    in.read(value.data(),static_cast<std::streamsize>(size));
    return !in.fail();
}
size_t bomSize(const std::string &bytes,std::string &encoding) {
    const struct { const char *bytes; size_t length; const char *encoding; } boms[] = {
        {"\xff\xfe\0\0",4,"UTF-32 LE"},{"\0\0\xfe\xff",4,"UTF-32 BE"},
        {"\xef\xbb\xbf",3,"UTF-8 BOM"},{"\xff\xfe",2,"UTF-16 LE"},{"\xfe\xff",2,"UTF-16 BE"}};
    for (const auto &bom : boms) if (bytes.compare(0,bom.length,bom.bytes,bom.length) == 0) {
        encoding = bom.encoding; return bom.length;
    }
    return 0;
}
bool partialBom(const std::string &bytes) {
    if (bytes.empty()) return false;
    for (const auto &bom : {std::string("\xff\xfe\0\0",4),std::string("\0\0\xfe\xff",4),
                            std::string("\xef\xbb\xbf",3),std::string("\xfe\xff",2)})
        if (bytes.size() < bom.size() && bom.compare(0,bytes.size(),bytes) == 0) return true;
    return false;
}
}
bool FileFollower::start(const std::string &path,const std::string &encoding,std::string &error) {
    error.clear();
    State s;
    std::ifstream in(fs::u8path(path),std::ios::binary);
    if (!TextEncoding::supported(encoding) || !in || !state(fs::u8path(path),s) ||
        !range(in,0,static_cast<size_t>(std::min<uintmax_t>(64,s.size)),prefix_) ||
        !range(in,s.size-std::min<uintmax_t>(64,s.size),static_cast<size_t>(std::min<uintmax_t>(64,s.size)),suffix_)) {
        error = "无法初始化文件跟随。"; return false;
    }
    path_ = path; encoding_ = encoding; identityA_ = s.a; identityB_ = s.b; offset_ = s.size; time_ = s.time;
    partial_.clear(); beginning_ = false; failed_ = false;
    return true;
}
bool FileFollower::startFrom(const std::string &path,const std::string &encoding,uint64_t offset,
                             const std::string &hash,const std::function<bool()> &cancelled,std::string &error) {
    error.clear();
    State before,after;
    std::ifstream in(fs::u8path(path),std::ios::binary);
    if (!TextEncoding::supported(encoding) || !in || !state(fs::u8path(path),before) || before.size < offset) {
        error = "跟随源文件已截断或不可读取，请重新打开。"; return false;
    }
    picosha2::hash256_one_by_one hasher;
    std::string bytes;
    for (uint64_t p = 0;p < offset;) {
        if (cancelled && cancelled()) { error = "已取消开启跟随。"; return false; }
        const auto n = static_cast<size_t>(std::min<uint64_t>(65536,offset-p));
        if (!range(in,p,n,bytes)) { error = "无法校验跟随源文件。"; return false; }
        hasher.process(bytes.begin(),bytes.end()); p += n;
    }
    hasher.finish();
    FileFollower next;
    if (picosha2::get_hash_hex_string(hasher) != hash ||
        !range(in,0,static_cast<size_t>(std::min<uint64_t>(64,offset)),next.prefix_) ||
        !range(in,offset-std::min<uint64_t>(64,offset),static_cast<size_t>(std::min<uint64_t>(64,offset)),next.suffix_) ||
        !state(fs::u8path(path),after) || before.a != after.a || before.b != after.b ||
        before.size != after.size || before.time != after.time) {
        error = "跟随源文件与打开的内容不一致，请重新打开。"; return false;
    }
    next.path_ = path; next.encoding_ = encoding; next.offset_ = offset;
    next.identityA_ = after.a; next.identityB_ = after.b; next.time_ = after.time;
    next.beginning_ = offset == 0;
    *this = std::move(next); return true;
}
FollowUpdate FileFollower::poll(size_t maximumBytes) {
    FollowUpdate update; update.encoding = encoding_;
    if (failed_ || path_.empty() || !maximumBytes) return update;
    const auto previous = *this;
    State s;
    const auto path = fs::u8path(path_);
    std::ifstream in(path,std::ios::binary);
    if (!in || !state(path,s)) { update.missing = true; update.error = "文件已移除或无法读取。"; return update; }
    std::string head, tail;
    if (!range(in,0,static_cast<size_t>(std::min<uintmax_t>(prefix_.size(),s.size)),head) ||
        !range(in,std::min(offset_,s.size)-std::min<uintmax_t>(suffix_.size(),std::min(offset_,s.size)),
               static_cast<size_t>(std::min<uintmax_t>(suffix_.size(),std::min(offset_,s.size))),tail)) {
        update.error = "文件跟随读取失败。"; failed_ = true; return update;
    }
    const bool reset = s.a != identityA_ || s.b != identityB_ || s.size < offset_ ||
                       head != prefix_ || tail != suffix_ ||
                       (s.size == offset_ && s.time != time_);
    if (reset) {
        offset_ = 0; partial_.clear(); prefix_.clear(); suffix_.clear(); beginning_ = true;
        identityA_ = s.a; identityB_ = s.b;
    }
    update.reset = reset;
    std::string bytes;
    const auto count = static_cast<size_t>(std::min<uintmax_t>(maximumBytes,s.size-offset_));
    if (!range(in,offset_,count,bytes)) {
        update.error = "文件正在变化，无法完整读取新增数据。"; failed_ = true; return update;
    }
    update.bytesRead = count;
    bytes = partial_ + bytes;
    size_t skip = 0, consumed = 0;
    if (beginning_) {
        if (!bytes.empty() && !partialBom(bytes)) { skip = bomSize(bytes,encoding_); beginning_ = false; }
    }
    if (!beginning_ && !TextEncoding::decodeAvailable(bytes.substr(skip),encoding_,update.text,consumed,update.error)) {
        failed_ = true; update.reset = false; return update;
    }
    update.ready = !beginning_ || bytes.empty();
    update.bomBytes = skip;
    update.bytes = bytes.substr(0,skip+consumed);
    partial_ = bytes.substr(skip+consumed);
    offset_ += count; time_ = s.time; update.encoding = encoding_;
    update.pending = offset_ < s.size || !partial_.empty();
    if (!range(in,0,static_cast<size_t>(std::min<uintmax_t>(64,offset_)),prefix_) ||
        !range(in,offset_-std::min<uintmax_t>(64,offset_),static_cast<size_t>(std::min<uintmax_t>(64,offset_)),suffix_)) {
        update.error = "文件跟随校验失败。"; failed_ = true;
    }
    State checked;
    if (!state(path,checked) || checked.a != s.a || checked.b != s.b ||
        checked.size != s.size || checked.time != s.time) {
        *this = previous;
        update = {}; update.ready = false; update.pending = true; update.encoding = encoding_;
    }
    return update;
}
