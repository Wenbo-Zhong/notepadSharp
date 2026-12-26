#include "AtomicFile.h"
#include "PlatformTrash.h"
#include <atomic>
#include <algorithm>
#include <filesystem>
#include <fstream>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#include <sys/stat.h>
#endif
namespace fs = std::filesystem;
namespace {
bool unchanged(const fs::path &path, const std::string &expected) {
    std::error_code ec;
    if (fs::is_symlink(fs::symlink_status(path,ec)) || ec ||
        !fs::is_regular_file(path,ec) || ec || fs::file_size(path,ec) != expected.size() || ec) return false;
    std::ifstream stream(path,std::ios::binary);
    if (!stream) return false;
    std::string bytes((std::istreambuf_iterator<char>(stream)),{});
    return !stream.bad() && bytes == expected;
}
}
static bool atomicWrite(const std::string &name, const std::string *expected,
                        const std::string &replacement, std::string &error) {
    error.clear();
    const auto path = fs::u8path(name);
    if (expected && !unchanged(path,*expected)) { error = "文件已变化、不可读取或为符号链接。"; return false; }
    static std::atomic<unsigned long> serial{0};
    auto temporary = path;
#ifdef _WIN32
    const auto pid = GetCurrentProcessId();
#else
    const auto pid = getpid();
#endif
    temporary += ".notepadsharp-" + std::to_string(pid) + "-" + std::to_string(++serial) + ".tmp";
    struct Cleanup {
        fs::path path;
        ~Cleanup() { std::error_code ec; fs::remove(path,ec); }
    } cleanup{temporary};
    bool written = false;
#ifdef _WIN32
    HANDLE file = CreateFileW(temporary.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (file == INVALID_HANDLE_VALUE) { error = "无法创建临时文件。"; return false; }
    size_t position = 0;
    while (position < replacement.size()) {
        DWORD count = 0;
        const auto chunk = static_cast<DWORD>(std::min<size_t>(replacement.size()-position,1024*1024));
        if (!WriteFile(file,replacement.data()+position,chunk,&count,nullptr) || count == 0) break;
        position += count;
    }
    written = position == replacement.size() && FlushFileBuffers(file);
    CloseHandle(file);
#else
    const int file = ::open(temporary.c_str(),O_WRONLY|O_CREAT|O_EXCL,0600);
    if (file < 0) { error = "无法创建临时文件。"; return false; }
    size_t position = 0;
    while (position < replacement.size()) {
        const auto count = ::write(file,replacement.data()+position,replacement.size()-position);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) break;
        position += static_cast<size_t>(count);
    }
    written = position == replacement.size() && ::fsync(file) == 0;
    if (::close(file) != 0) written = false;
#endif
    if (!written) { error = "写入临时文件失败。"; return false; }
    std::error_code ec;
    if (expected) {
        const auto permissions = fs::status(path,ec).permissions();
        if (ec) { error = "读取文件权限失败。"; return false; }
        fs::permissions(temporary,permissions,ec);
        if (ec) { error = "保留文件权限失败。"; return false; }
        if (!unchanged(path,*expected)) { error = "预览后文件已变化，未覆盖。"; return false; }
    }
#ifdef _WIN32
    if (!(expected ? ReplaceFileW(path.c_str(),temporary.c_str(),nullptr,0,nullptr,nullptr)
                   : MoveFileExW(temporary.c_str(),path.c_str(),MOVEFILE_WRITE_THROUGH))) {
        error = "原子替换失败。"; return false;
    }
#else
    if (expected) {
        fs::rename(temporary,path,ec);
        if (ec) { error = "原子替换失败：" + ec.message(); return false; }
    } else if (::link(temporary.c_str(),path.c_str()) != 0) {
        error = "创建文件失败或目标已存在。"; return false;
    }
#endif
    return true;
}
bool replaceFileChecked(const std::string &path, const std::string &expected,
                        const std::string &replacement, std::string &error) {
    return atomicWrite(path,&expected,replacement,error);
}
bool createFileExclusive(const std::string &path,const std::string &bytes,std::string &error) {
    return atomicWrite(path,nullptr,bytes,error);
}
bool writeFileAtomic(const std::string &path, const std::string &bytes, std::string &error) {
    std::error_code ec;
    const auto target = fs::u8path(path);
    const auto status = fs::symlink_status(target,ec);
    if (ec && ec != std::errc::no_such_file_or_directory) { error = ec.message(); return false; }
    if (!fs::exists(status)) return atomicWrite(path,nullptr,bytes,error);
    if (!fs::is_regular_file(status)) { error = "目标不是普通文件。"; return false; }
    std::ifstream in(target,std::ios::binary);
    if (!in) { error = "无法读取现有文件。"; return false; }
    std::string expected((std::istreambuf_iterator<char>(in)),{});
    if (in.bad()) { error = "无法读取现有文件。"; return false; }
    // Windows cannot replace the target while this stream holds it open.
    in.close();
    return atomicWrite(path,&expected,bytes,error);
}

bool writeStreamAtomic(const std::string &name,const FileStreamWriter &writer,
                       const std::function<bool()> &validator,std::string &error) {
    error.clear();
    const auto path = fs::u8path(name);
    std::error_code ec;
    auto valid = [&] {
        return !fs::is_symlink(fs::symlink_status(path,ec)) && !ec &&
               fs::is_regular_file(path,ec) && !ec && validator();
    };
    if (validator && !valid()) { error = "文件已变化或不是普通文件，未覆盖。"; return false; }
    static std::atomic<unsigned long> serial{0};
#ifdef _WIN32
    const auto pid = GetCurrentProcessId();
#else
    const auto pid = getpid();
#endif
    auto temporary = path;
    temporary += ".notepadsharp-stream-"+std::to_string(pid)+"-"+std::to_string(++serial)+".tmp";
#ifdef _WIN32
    HANDLE file = CreateFileW(temporary.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (file == INVALID_HANDLE_VALUE) { error = "无法创建流式临时文件。"; return false; }
#else
    const int file = ::open(temporary.c_str(),O_WRONLY|O_CREAT|O_EXCL,0600);
    if (file < 0) { error = "无法创建流式临时文件。"; return false; }
#endif
    struct Cleanup {
        fs::path path;
        ~Cleanup() { std::error_code ignored; fs::remove(path,ignored); }
    } cleanup{temporary};
    bool ioOk = true;
    FileByteSink sink = [&](const char *data,size_t length) {
        while (length) {
#ifdef _WIN32
            DWORD count = 0;
            if (!WriteFile(file,data,static_cast<DWORD>(std::min<size_t>(length,65536)),&count,nullptr) || !count) { ioOk = false; return false; }
#else
            const auto count = ::write(file,data,std::min<size_t>(length,65536));
            if (count < 0 && errno == EINTR) continue;
            if (count <= 0) { ioOk = false; return false; }
#endif
            data += count; length -= static_cast<size_t>(count);
        }
        return true;
    };
    bool produced = false;
    try { produced = writer(sink,error); }
    catch (...) { error = "流式写入异常，未覆盖。"; }
#ifdef _WIN32
    const bool flushed = FlushFileBuffers(file) != 0;
    CloseHandle(file);
#else
    const bool flushed = ::fsync(file) == 0;
    const bool closed = ::close(file) == 0;
    ioOk = ioOk && closed;
#endif
    if (!produced || !ioOk || !flushed) { if (error.empty()) error = "流式写入失败，未覆盖。"; return false; }
    if (validator) {
        const auto permissions = fs::status(path,ec).permissions();
        if (!ec) fs::permissions(temporary,permissions,ec);
        if (ec || !valid()) { error = "写入期间原文件已变化或权限无法保留，未覆盖。"; return false; }
    }
#ifdef _WIN32
    if (!(validator ? ReplaceFileW(path.c_str(),temporary.c_str(),nullptr,0,nullptr,nullptr)
                    : MoveFileExW(temporary.c_str(),path.c_str(),MOVEFILE_WRITE_THROUGH))) {
        error = "发布流式文件失败。"; return false;
    }
#else
    if (validator) {
        fs::rename(temporary,path,ec);
        if (ec) { error = "发布流式文件失败："+ec.message(); return false; }
    } else if (::link(temporary.c_str(),path.c_str()) != 0) {
        error = "目标已存在或发布流式文件失败。"; return false;
    }
#endif
    return true;
}

bool appendFileDurable(const std::string &name,uint64_t expectedSize,const std::string &bytes,std::string &error) {
    const auto path = fs::u8path(name);
    std::error_code ec;
    if (!fs::is_regular_file(fs::symlink_status(path,ec)) || ec) { error = "增量交换文件不是普通文件。"; return false; }
#ifdef _WIN32
    HANDLE file = CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if (file == INVALID_HANDLE_VALUE) { error = "无法打开交换增量。"; return false; }
    LARGE_INTEGER length{}, offset{}; offset.QuadPart = static_cast<LONGLONG>(expectedSize);
    bool ok = GetFileSizeEx(file,&length) && static_cast<uint64_t>(length.QuadPart) == expectedSize &&
              SetFilePointerEx(file,offset,nullptr,FILE_BEGIN);
    size_t written = 0;
    while (ok && written < bytes.size()) {
        DWORD n = 0;
        ok = WriteFile(file,bytes.data()+written,static_cast<DWORD>(std::min<size_t>(bytes.size()-written,65536)),&n,nullptr) && n;
        written += n;
    }
    ok = ok && FlushFileBuffers(file);
    if (!ok && static_cast<uint64_t>(length.QuadPart) == expectedSize) {
        SetFilePointerEx(file,offset,nullptr,FILE_BEGIN); SetEndOfFile(file); FlushFileBuffers(file);
    }
    CloseHandle(file);
#else
    const int file = ::open(path.c_str(),O_WRONLY|O_NOFOLLOW);
    if (file < 0) { error = "无法打开交换增量。"; return false; }
    struct stat status{};
    const bool matched = ::fstat(file,&status) == 0 && S_ISREG(status.st_mode) &&
                         static_cast<uint64_t>(status.st_size) == expectedSize;
    bool ok = matched && ::lseek(file,static_cast<off_t>(expectedSize),SEEK_SET) >= 0;
    size_t written = 0;
    while (ok && written < bytes.size()) {
        const auto n = ::write(file,bytes.data()+written,bytes.size()-written);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) { ok = false; break; }
        written += static_cast<size_t>(n);
    }
    ok = ok && ::fsync(file) == 0;
    if (!ok && matched) { ::ftruncate(file,static_cast<off_t>(expectedSize)); ::fsync(file); }
    if (::close(file) != 0) ok = false;
#endif
    if (!ok) error = "交换增量追加或同步失败，内容未应用。";
    return ok;
}
bool renameFileChecked(const std::string &source,const std::string &target,const std::string &expected,std::string &error) {
    return renameFileValidated(source,target,[&](const std::string &p) { return unchanged(fs::u8path(p),expected); },error);
}
bool renameFileValidated(const std::string &source,const std::string &target,
    const std::function<bool(const std::string &)> &validator,std::string &error) {
    error.clear(); const auto from = fs::u8path(source),to = fs::u8path(target);
    std::error_code ec;
    if (!validator || !fs::is_regular_file(fs::symlink_status(from,ec)) || ec || !validator(source)) {
        error = "源文件已变化，未重命名。"; return false;
    }
#ifdef _WIN32
    if (!MoveFileExW(from.c_str(),to.c_str(),MOVEFILE_WRITE_THROUGH)) { error = "重命名失败：目标已存在或不在同一文件系统。"; return false; }
#else
    // A case-only change on a case-insensitive volume names the same entry.
    // Refuse a separately existing entry (including another hard link).
    if (fs::equivalent(from,to,ec) && !ec && from.parent_path() == to.parent_path() &&
        from.filename() != to.filename()) {
        bool exactTarget = false;
        for (fs::directory_iterator it(from.parent_path(),ec),end; !ec && it != end;it.increment(ec))
            if (it->path().filename() == to.filename()) exactTarget = true;
        if (!ec && !exactTarget && validator(source) && ::rename(from.c_str(),to.c_str()) == 0) return true;
        error = "重命名失败：目标已经存在或源文件变化。"; return false;
    }
    ec.clear();
    // link exclusively creates the new name; no overwrite on any platform.
    if (::link(from.c_str(),to.c_str()) != 0) { error = "重命名失败：目标已存在或不在同一文件系统。"; return false; }
    if (!validator(source) || !validator(target) || !fs::equivalent(from,to,ec) || ec || ::unlink(from.c_str()) != 0) {
        ::unlink(to.c_str()); error = "重命名期间文件变化或删除旧名称失败。"; return false;
    }
#endif
    return true;
}
bool trashFileChecked(const std::string &path,const std::string &expected,std::string &error,std::string *trashedPath) {
    return trashFileValidated(path,[&] { return unchanged(fs::u8path(path),expected); },error,trashedPath);
}
bool trashFileValidated(const std::string &path,const std::function<bool()> &validator,std::string &error,std::string *trashedPath) {
    error.clear();
    std::error_code ec;
    if (!validator || !fs::is_regular_file(fs::symlink_status(fs::u8path(path),ec)) || ec || !validator()) {
        error = "文件已变化，未移入回收站。"; return false;
    }
    return platformTrash(path,error,trashedPath);
}
